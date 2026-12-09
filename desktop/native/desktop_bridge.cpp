// Ponte JNI da versão de PC (Windows). Liga o app Kotlin/Compose do desktop aos mesmos núcleos
// GB/GBC/GBA do Android. Diferenças em relação ao jni_bridge.cpp do Android:
//  - O vídeo não usa OpenGL aqui: o Kotlin copia o último quadro (já com o filtro HQ, se houver) e desenha.
//  - O som é tocado pelo Kotlin (Java Sound), que puxa as amostras com audioRead().
//  - O controle de Xbox/USB é lido aqui pelo XInput (só no Windows).
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio_engine.hpp"
#include "gb_core.hpp"
#include "gba_core.hpp"
#include "snes_core.hpp"
#include "sms_core.hpp"
#include "pixel_scaler.hpp"
#include "rewind_buffer.hpp"
#include "triple_video_buffer.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#endif

namespace {
GbCore gCore;
gba::GBA gGba;
snes::Snes gSnes;
sms::Sms gSms;
AudioEngine gAudio;
TripleVideoBuffer gTripleVideo;
pxs::Scaler gScaler;
std::mutex gMutex;
std::thread gEmuThread;
std::atomic<bool> gIsGba{false};
std::atomic<bool> gIsSnes{false};
std::atomic<bool> gIsSms{false};   // Master System e Game Gear
std::atomic<uint16_t> gSmsKeys{0};
std::atomic<uint16_t> gSnesKeys{0};
std::atomic<bool> gEmuThreadQuit{false};
std::atomic<bool> gEmuRunning{false};
std::atomic<bool> gEmuMute{false};
std::atomic<float> gEmuVol{1.0f};
std::atomic<int> gEmuFfMul{1};
std::atomic<bool> gEmuSlow{false};
std::atomic<uint16_t> gGbaKeys{0};
std::atomic<bool> gRewindOn{false};
std::atomic<bool> gGbaIdleLoop{true};
RewindBuffer gRewind;        // protegido por gMutex
int gRewindFrames = 0;       // protegido por gMutex
constexpr int kRewindEvery = 45;

// Último quadro entregue ao Kotlin (para repetir quando não há quadro novo e o filtro muda).
std::vector<uint32_t> gLastFrame(TripleVideoBuffer::kMaxPixels, 0xFF000000u);
int gLastW = 160, gLastH = 144;
int gLastFilter = -1;

void captureRewindLocked() {
    std::vector<uint8_t>& slot = gRewind.beginPush();
    if (gIsSms) gSms.save_state_into(slot);
    else if (gIsSnes) gSnes.save_state_into(slot);
    else if (gIsGba) gGba.save_state_into(slot);
    else gCore.saveStateInto(slot);
    if (!slot.empty()) gRewind.commitPush();
}

void emuThreadLoop() {
#if defined(_WIN32)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    timeBeginPeriod(1);
#endif
    using clock = std::chrono::steady_clock;
    auto nextFrameAt = clock::now();

    while (!gEmuThreadQuit.load(std::memory_order_acquire)) {
        if (!gEmuRunning.load(std::memory_order_acquire)) {
            nextFrameAt = clock::now();
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            continue;
        }
        const int ffMul = std::max(1, gEmuFfMul.load(std::memory_order_relaxed));
        const bool slow = gEmuSlow.load(std::memory_order_relaxed) && ffMul == 1;
        const bool mute = gEmuMute.load(std::memory_order_relaxed);
        const float vol = gEmuVol.load(std::memory_order_relaxed);

        // GB/GBA: com som ligado, a fila de áudio dita o ritmo do emulador.
        // SNES: o ritmo vem do relógio de quadros (60,1 Hz NTSC / 50 Hz PAL) e o som se ajusta a ele
        // (rateCorrection), como no Android.
        const bool isSnes = gIsSnes.load(std::memory_order_relaxed);
        const bool isSms = gIsSms.load(std::memory_order_relaxed);
        const bool useAudioClock = !isSnes && !isSms && !mute && !slow && gAudio.isActive();
        if (useAudioClock) {
            const int highWater = gAudio.prebufferFrames() + 900;
            if (gAudio.available() >= highWater) {
                nextFrameAt = clock::now();
                std::this_thread::sleep_for(std::chrono::microseconds(1500));
                continue;
            }
        } else {
            const double factor = slow ? 0.5 : 1.0;
            const auto frameDur = std::chrono::duration_cast<clock::duration>(
                std::chrono::duration<double, std::milli>((1000.0 / (isSms ? gSms.frame_rate() : isSnes ? gSnes.frame_rate() : 59.7275)) / factor));
            auto now = clock::now();
            if (now < nextFrameAt) {
                auto rem = nextFrameAt - now;
                if (rem > std::chrono::milliseconds(1)) std::this_thread::sleep_for(rem - std::chrono::microseconds(400));
                continue;
            }
            nextFrameAt += frameDur;
            if (now - nextFrameAt > frameDur * 3) nextFrameAt = now + frameDur;
        }

        bool publish = false;
        int pubW = 160, pubH = 144;
        {
            std::lock_guard<std::mutex> lk(gMutex);
            const int subSteps = std::min(10, ffMul);
            for (int sub = 0; sub < subSteps; ++sub) {
                const bool isLastSub = (sub == subSteps - 1);
                const bool skipRender = (ffMul > 1) && !isLastSub;
                const bool wantAudio = !mute && (ffMul == 1 ||
                    (gAudio.isActive() ? (gAudio.available() < gAudio.prebufferFrames() + 300) : isLastSub));
                if (isSms) {
                    gSms.set_keys(gSmsKeys.load(std::memory_order_relaxed));
                    gSms.run_frame(&gAudio, !wantAudio, vol, skipRender);
                    if (!skipRender) {
                        const int sw = gSms.width(), sh = gSms.height();
                        std::memcpy(gTripleVideo.writeBuffer(), gSms.framebuffer(), static_cast<size_t>(sw) * sh * sizeof(uint32_t));
                        pubW = sw;
                        pubH = sh;
                        publish = true;
                    }
                } else if (isSnes) {
                    gSnes.set_keys(gSnesKeys.load(std::memory_order_relaxed));
                    gSnes.run_frame(&gAudio, !wantAudio, vol, skipRender);
                    if (!skipRender) {
                        std::memcpy(gTripleVideo.writeBuffer(), gSnes.framebuffer(), snes::kScreenW * snes::kScreenH * sizeof(uint32_t));
                        pubW = snes::kScreenW;
                        pubH = snes::kScreenH;
                        publish = true;
                    }
                } else if (gIsGba) {
                    gGba.set_idle_loop(gGbaIdleLoop.load(std::memory_order_relaxed));
                    gGba.set_keys(gGbaKeys.load(std::memory_order_relaxed));
                    gGba.run_frame(&gAudio, !wantAudio, vol, 1, skipRender);
                    if (!skipRender) {
                        std::memcpy(gTripleVideo.writeBuffer(), gGba.framebuffer(), gba::kScreenW * gba::kScreenH * sizeof(uint32_t));
                        pubW = gba::kScreenW;
                        pubH = gba::kScreenH;
                        publish = true;
                    }
                } else {
                    gCore.runFrame(skipRender, &gAudio, !wantAudio, vol, 1, false);
                    if (!skipRender) {
                        std::memcpy(gTripleVideo.writeBuffer(), gCore.framebuffer(), 160 * 144 * sizeof(uint32_t));
                        publish = true;
                    }
                }
            }
            if (ffMul == 1 && gRewindOn.load(std::memory_order_relaxed) && ++gRewindFrames >= kRewindEvery) {
                gRewindFrames = 0;
                captureRewindLocked();
            }
        }
        if (publish) gTripleVideo.publishWrite(pubW, pubH);
    }
#if defined(_WIN32)
    timeEndPeriod(1);
#endif
}

void ensureEmuThreadStarted() {
    if (!gEmuThread.joinable()) {
        gEmuThreadQuit.store(false, std::memory_order_release);
        gEmuThread = std::thread(emuThreadLoop);
    }
}

void stopEmuThread() {
    gEmuRunning.store(false, std::memory_order_release);
    if (gEmuThread.joinable()) {
        gEmuThreadQuit.store(true, std::memory_order_release);
        gEmuThread.join();
    }
    gEmuThreadQuit.store(false, std::memory_order_release);
}

// Se o processo terminar sem chamar shutdown(), a thread ainda estaria rodando quando os globais
// fossem destruídos (o que derruba o programa). Este guarda para a thread antes disso.
struct ThreadGuard {
    ~ThreadGuard() { stopEmuThread(); }
} gThreadGuard;

jbyteArray toJava(JNIEnv* env, const uint8_t* data, size_t size) {
    if (!data || !size) return nullptr;
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(size));
    if (arr) env->SetByteArrayRegion(arr, 0, static_cast<jsize>(size), reinterpret_cast<const jbyte*>(data));
    return arr;
}

std::vector<uint8_t> fromJava(JNIEnv* env, jbyteArray arr) {
    std::vector<uint8_t> out;
    if (!arr) return out;
    const jsize len = env->GetArrayLength(arr);
    out.resize(static_cast<size_t>(len));
    if (len > 0) env->GetByteArrayRegion(arr, 0, len, reinterpret_cast<jbyte*>(out.data()));
    return out;
}
} // namespace

#define FN(name) JNICALL Java_com_irinelstudio_amethyst_desktop_NativeCore_##name

extern "C" {

// Devolve 0 = falhou, 1 = GB/GBC, 2 = GBA, 3 = SNES (forceModel 4), 4 = Master System (5, 7 = PAL, 8 = SG-1000), 5 = Game Gear (6).
JNIEXPORT jint FN(loadRom)(JNIEnv* env, jclass, jbyteArray romArr, jint forceModel) {
    std::vector<uint8_t> rom = fromJava(env, romArr);
    if (rom.empty()) return 0;
    std::lock_guard<std::mutex> lk(gMutex);
    const size_t sz = rom.size();
    const bool isSms = (forceModel >= 5 && forceModel <= 8);   // 5 SMS, 6 GG, 7 SMS PAL, 8 SG-1000
    const bool isSnes = (forceModel == 4);
    const bool isGba = !isSnes && !isSms && ((forceModel == 3) || (sz >= 0xC0 && rom[0xB2] == 0x96 && (rom[3] == 0xEA || sz > 0x400000)));
    jint result = 0;
    gIsSnes = false;
    gIsSms = false;
    if (isSms) {
        gIsGba = false;
        gIsSms = gSms.load_rom(rom.data(), sz, forceModel == 6, forceModel == 7, forceModel == 8);
        if (gIsSms) result = forceModel == 6 ? 5 : 4;
        gTripleVideo.resetSize(gSms.width(), gSms.height());
    } else if (isSnes) {
        gIsGba = false;
        gIsSnes = gSnes.load_rom(rom.data(), sz);
        if (gIsSnes) result = 3;
        gTripleVideo.resetSize(snes::kScreenW, snes::kScreenH);
    } else if (isGba) {
        gIsGba = gGba.load_rom(std::move(rom));
        if (gIsGba) {
            gGba.reset();
            result = 2;
        }
        gTripleVideo.resetSize(gba::kScreenW, gba::kScreenH);
    } else {
        gIsGba = false;
        gCore.loadRom(rom.data(), sz, forceModel);
        gTripleVideo.resetSize(160, 144);
        result = 1;
    }
    gRewind.clear();
    gRewindFrames = 0;
    gAudio.clear();
    ensureEmuThreadStarted();
    return result;
}

JNIEXPORT jboolean FN(loadGbaBios)(JNIEnv* env, jclass, jbyteArray biosArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!biosArr) {
        gGba.bus.bios_loaded = false;
        return JNI_TRUE;
    }
    std::vector<uint8_t> v = fromJava(env, biosArr);
    if (v.size() != 0x4000) return JNI_FALSE;
    return gGba.bus.load_bios(v) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void FN(reset)(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsSms) {
        gSms.reset();
        gTripleVideo.resetSize(gSms.width(), gSms.height());
    } else if (gIsSnes) {
        gSnes.reset();
        gTripleVideo.resetSize(snes::kScreenW, snes::kScreenH);
    } else if (gIsGba) {
        gGba.reset();
        gTripleVideo.resetSize(gba::kScreenW, gba::kScreenH);
    } else {
        gCore.reset();
        gTripleVideo.resetSize(160, 144);
    }
    gAudio.clear();
}

// Máscaras com bit 1 = apertado. Direções: 0 Direita, 1 Esquerda, 2 Cima, 3 Baixo.
// Botões: 0 A, 1 B, 2 Select, 3 Start, 4 R, 5 L, 6 X, 7 Y (X/Y só no SNES).
JNIEXPORT void FN(setInput)(JNIEnv*, jclass, jint dirs, jint btns) {
    {
        // Master System / Game Gear: A = botão 1, B = botão 2, Start = Pause (SMS) ou Start (GG)
        uint16_t m = 0;
        if (dirs & 1) m |= sms::Key::Right;
        if (dirs & 2) m |= sms::Key::Left;
        if (dirs & 4) m |= sms::Key::Up;
        if (dirs & 8) m |= sms::Key::Down;
        if (btns & 1) m |= sms::Key::B1;
        if (btns & 2) m |= sms::Key::B2;
        if (btns & 8) m |= sms::Key::Start;
        gSmsKeys.store(m, std::memory_order_relaxed);
    }
    {
        uint16_t m = 0;
        if (dirs & 1) m |= snes::Key::Right;
        if (dirs & 2) m |= snes::Key::Left;
        if (dirs & 4) m |= snes::Key::Up;
        if (dirs & 8) m |= snes::Key::Down;
        if (btns & 1) m |= snes::Key::A;
        if (btns & 2) m |= snes::Key::B;
        if (btns & 4) m |= snes::Key::Select;
        if (btns & 8) m |= snes::Key::Start;
        if (btns & 16) m |= snes::Key::R;
        if (btns & 32) m |= snes::Key::L;
        if (btns & 64) m |= snes::Key::X;
        if (btns & 128) m |= snes::Key::Y;
        gSnesKeys.store(m, std::memory_order_relaxed);
    }
    const uint16_t d = static_cast<uint16_t>(dirs & 0x0F);
    const uint16_t b = static_cast<uint16_t>(btns & 0x3F);
    gGbaKeys.store(static_cast<uint16_t>((b & 0x0Fu) | (d << 4) | ((b & 0x30u) << 4)), std::memory_order_relaxed);
    gCore.setInput(static_cast<uint8_t>(~d & 0x0F), static_cast<uint8_t>(~b & 0x0F));
}

JNIEXPORT void FN(setEmuState)(JNIEnv*, jclass, jboolean running, jboolean mute, jfloat vol, jint ffMul, jboolean slowMo,
                               jboolean rewindOn) {
    gRewindOn.store(rewindOn, std::memory_order_relaxed);
    gEmuMute.store(mute, std::memory_order_relaxed);
    gEmuVol.store(vol, std::memory_order_relaxed);
    gEmuFfMul.store(ffMul, std::memory_order_relaxed);
    gEmuSlow.store(slowMo, std::memory_order_relaxed);
    gEmuRunning.store(running, std::memory_order_release);
}

JNIEXPORT void FN(setDmgPalette)(JNIEnv*, jclass, jint idx) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.setDmgPalette(idx);
}

JNIEXPORT void FN(setLcdColor)(JNIEnv*, jclass, jboolean on) {
    gCore.setLcdColor(on);
    gGba.set_lcd_color(on);
    gSnes.set_lcd_color(on);
    gSms.set_lcd_color(on);
}

JNIEXPORT void FN(setAudioFilter)(JNIEnv*, jclass, jint mode) {
    gGba.set_audio_filter(mode);
    gSnes.set_audio_filter(mode);
    gSms.set_audio_filter(mode);
    gCore.setAudioFilter(mode);
}

JNIEXPORT void FN(setGbaIdleLoop)(JNIEnv*, jclass, jboolean on) {
    gGbaIdleLoop.store(on, std::memory_order_relaxed);
}

JNIEXPORT void FN(setCheats)(JNIEnv* env, jclass, jobjectArray codes) {
    std::lock_guard<std::mutex> lk(gMutex);
    std::vector<std::string> list;
    if (codes) {
        const jsize n = env->GetArrayLength(codes);
        for (jsize i = 0; i < n; ++i) {
            auto jstr = static_cast<jstring>(env->GetObjectArrayElement(codes, i));
            if (!jstr) continue;
            if (const char* utf = env->GetStringUTFChars(jstr, nullptr)) {
                list.emplace_back(utf);
                env->ReleaseStringUTFChars(jstr, utf);
            }
            env->DeleteLocalRef(jstr);
        }
    }
    gCore.setCheats(list);
    gGba.set_cheats(list);
    gSnes.set_cheats(list);
    gSms.set_cheats(list);
}

// ---------- Som ----------

JNIEXPORT jboolean FN(startAudio)(JNIEnv*, jclass, jint sampleRate, jint bufferMode) {
    gAudio.setSampleRate(sampleRate);
    return gAudio.start(bufferMode) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void FN(stopAudio)(JNIEnv*, jclass) {
    gAudio.stop();
}

JNIEXPORT void FN(setAudioPaused)(JNIEnv*, jclass, jboolean paused) {
    gAudio.setPaused(paused);
}

// Preenche out com 'frames' quadros estéreo em PCM 16 bits little-endian (4 bytes por quadro).
JNIEXPORT void FN(audioRead)(JNIEnv* env, jclass, jbyteArray out, jint frames) {
    const jsize cap = env->GetArrayLength(out) / 4;
    const int n = std::max(0, std::min<int>(frames, cap));
    if (!n) return;
    static thread_local std::vector<float> mix;
    static thread_local std::vector<int16_t> pcm;
    mix.resize(static_cast<size_t>(n) * 2);
    pcm.resize(static_cast<size_t>(n) * 2);
    gAudio.render(mix.data(), n);
    for (size_t i = 0; i < mix.size(); ++i) {
        float v = std::max(-1.0f, std::min(1.0f, mix[i]));
        pcm[i] = static_cast<int16_t>(v * 32767.0f);
    }
    env->SetByteArrayRegion(out, 0, n * 4, reinterpret_cast<const jbyte*>(pcm.data()));
}

// ---------- Vídeo ----------

// Copia o quadro mais novo para out (RGBA8, 4 bytes por pixel), já ampliado na CPU quando
// filterMode é 2 (Nítido) ou 3, 4, 5 (filtros HQ, veja pixel_scaler.hpp). Devolve (largura << 16) | altura, ou 0 se não há
// quadro novo e o filtro não mudou.
JNIEXPORT jint FN(copyFrame)(JNIEnv* env, jclass, jbyteArray out, jint filterMode) {
    int w = 160, h = 144;
    const uint32_t* fb = gTripleVideo.acquireReadIfUpdated(w, h);
    if (fb) {
        std::memcpy(gLastFrame.data(), fb, static_cast<size_t>(w) * h * sizeof(uint32_t));
        gLastW = w;
        gLastH = h;
    } else if (filterMode == gLastFilter) {
        return 0;
    }
    gLastFilter = filterMode;
    int outW = gLastW, outH = gLastH;
    const uint32_t* src = gLastFrame.data();
    if (filterMode >= 3) {
        src = gScaler.run(gLastFrame.data(), gLastW, gLastH, filterMode, outW, outH);
    } else if (filterMode == 2) {
        // Nítido: amplia 3x sem misturar cores; o Kotlin termina a ampliação com filtro suave,
        // então só a borda entre os pixels fica suavizada.
        static std::vector<uint32_t> sharp;
        outW = gLastW * 3;
        outH = gLastH * 3;
        sharp.resize(static_cast<size_t>(outW) * outH);
        for (int y = 0; y < outH; ++y) {
            const uint32_t* row = gLastFrame.data() + static_cast<size_t>(y / 3) * gLastW;
            uint32_t* dst = sharp.data() + static_cast<size_t>(y) * outW;
            for (int x = 0; x < outW; ++x) dst[x] = row[x / 3];
        }
        src = sharp.data();
    }
    const jsize bytes = static_cast<jsize>(outW) * outH * 4;
    if (env->GetArrayLength(out) < bytes) return 0;
    env->SetByteArrayRegion(out, 0, bytes, reinterpret_cast<const jbyte*>(src));
    return (outW << 16) | outH;
}

JNIEXPORT jint FN(consumeFrameDelta)(JNIEnv*, jclass) {
    return gTripleVideo.consumeFrameDelta();
}

// ---------- Saves ----------

JNIEXPORT jbyteArray FN(getSramIfDirty)(JNIEnv* env, jclass, jboolean force) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsSms) {
        if (!force && !gSms.save_dirty()) return nullptr;
        if (!gSms.save_size()) return nullptr;
        jbyteArray arr = toJava(env, gSms.save_data(), gSms.save_size());
        if (arr) gSms.clear_save_dirty();
        return arr;
    }
    if (gIsSnes) {
        if (!force && !gSnes.save_dirty()) return nullptr;
        jbyteArray arr = toJava(env, gSnes.save_data(), gSnes.save_size());
        if (arr) gSnes.clear_save_dirty();
        return arr;
    }
    if (gIsGba) {
        if (!force && !gGba.bus.save_dirty) return nullptr;
        jbyteArray arr = toJava(env, gGba.bus.save_data(), gGba.bus.save_size());
        if (arr) gGba.bus.save_dirty = false;
        return arr;
    }
    if (!force && !gCore.isEramDirty()) return nullptr;
    jbyteArray arr = toJava(env, gCore.getSramData(), gCore.getSramSize());
    if (arr) gCore.clearEramDirty();
    return arr;
}

JNIEXPORT void FN(setSram)(JNIEnv* env, jclass, jbyteArray sramArr) {
    std::vector<uint8_t> v = fromJava(env, sramArr);
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsSms) gSms.load_save_data(v.data(), v.size());
    else if (gIsSnes) gSnes.load_save_data(v.data(), v.size());
    else if (gIsGba) gGba.bus.load_save_data(v.data(), v.size());
    else gCore.setSramData(v.data(), v.size());
}

JNIEXPORT jbyteArray FN(getRtcData)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba || gIsSnes || gIsSms || !gCore.hasRtc()) return nullptr;
    auto rtc = gCore.getRtcData();
    return toJava(env, rtc.data(), rtc.size());
}

JNIEXPORT void FN(setRtcData)(JNIEnv* env, jclass, jbyteArray rtcArr) {
    std::vector<uint8_t> v = fromJava(env, rtcArr);
    if (v.empty()) return;
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.setRtcData(v.data(), v.size());
}

// [tipo de save/MBC, tem RTC, modelo (0 GB, 1 GBC, 2 GBA, 4 SNES), tamanho da ROM, tamanho do save]
JNIEXPORT jintArray FN(getCartInfo)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsSms) {
        jint sb[5] = {gSms.mapper(), 0, gSms.is_gg() ? 6 : gSms.is_sg() ? 8 : 5, static_cast<jint>(gSms.rom_size()), static_cast<jint>(gSms.save_size())};
        jintArray a = env->NewIntArray(5);
        if (a) env->SetIntArrayRegion(a, 0, 5, sb);
        return a;
    }
    if (gIsSnes) {
        jint sb[5] = {gSnes.map_mode(), 0, 4, static_cast<jint>(gSnes.rom_size()), static_cast<jint>(gSnes.save_size())};
        jintArray a = env->NewIntArray(5);
        if (a) env->SetIntArrayRegion(a, 0, 5, sb);
        return a;
    }
    const jint gbaSavKind = gGba.bus.has_eeprom() ? 4 : (gGba.bus.save_kind == 2 ? 3 : (gGba.bus.save_kind == 1 ? 2 : 1));
    jint buf[5] = {
        gIsGba ? gbaSavKind : gCore.getMbc(),
        gIsGba ? (gGba.bus.has_rtc ? 1 : 0) : (gCore.hasRtc() ? 1 : 0),
        gIsGba ? 2 : (gCore.isCgb() ? 1 : 0),
        static_cast<jint>(gIsGba ? gGba.bus.rom.size() : gCore.getRomSize()),
        static_cast<jint>(gIsGba ? gGba.bus.save_size() : gCore.getSramSize())};
    jintArray arr = env->NewIntArray(5);
    if (arr) env->SetIntArrayRegion(arr, 0, 5, buf);
    return arr;
}

JNIEXPORT jbyteArray FN(saveState)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    auto st = gIsSms ? gSms.save_state() : gIsSnes ? gSnes.save_state() : (gIsGba ? gGba.save_state() : gCore.saveState());
    return toJava(env, st.data(), st.size());
}

JNIEXPORT jboolean FN(loadState)(JNIEnv* env, jclass, jbyteArray stateArr) {
    std::vector<uint8_t> v = fromJava(env, stateArr);
    std::lock_guard<std::mutex> lk(gMutex);
    const bool ok = !v.empty() && (gIsSms ? gSms.load_state(v.data(), v.size())
                                   : gIsSnes ? gSnes.load_state(v.data(), v.size())
                                   : gIsGba ? gGba.load_state(v.data(), v.size()) : gCore.loadState(v.data(), v.size()));
    gAudio.clear();
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean FN(rewindStep)(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    const std::vector<uint8_t>* st = gRewind.pop();
    if (!st) return JNI_FALSE;
    const bool ok = gIsSms ? gSms.load_state(st->data(), st->size())
                  : gIsSnes ? gSnes.load_state(st->data(), st->size())
                  : gIsGba ? gGba.load_state(st->data(), st->size()) : gCore.loadState(st->data(), st->size());
    gRewindFrames = 0;
    gAudio.clear();
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void FN(rewindClear)(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    gRewind.clear();
    gRewindFrames = 0;
}

// ---------- Controle (XInput) ----------

// Lê o primeiro controle de Xbox (ou compatível) conectado.
// Devolve (botões << 4) | direções, no mesmo formato de setInput. -1 = nenhum controle.
JNIEXPORT jint FN(pollGamepad)(JNIEnv*, jclass) {
#if defined(_WIN32)
    // O XInput é carregado na hora: a versão 1.4 vem no Windows 8 em diante, a 9.1.0 em todos.
    using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static GetStateFn getState = [] {
        for (const char* dll : {"xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll"}) {
            if (HMODULE m = LoadLibraryA(dll)) {
                if (auto fn = reinterpret_cast<GetStateFn>(reinterpret_cast<void*>(GetProcAddress(m, "XInputGetState")))) return fn;
            }
        }
        return GetStateFn(nullptr);
    }();
    if (!getState) return -1;
    // Procurar controles desconectados é lento no XInput: só tenta de novo a cada ~2 s.
    static int idleChecks = 0;
    static DWORD lastPad = 0;
    for (DWORD k = 0; k < XUSER_MAX_COUNT; ++k) {
        const DWORD i = (lastPad + k) % XUSER_MAX_COUNT;
        if (k > 0 && idleChecks > 0) break;
        XINPUT_STATE st{};
        if (getState(i, &st) != ERROR_SUCCESS) continue;
        lastPad = i;
        idleChecks = 0;
        const WORD b = st.Gamepad.wButtons;
        const SHORT lx = st.Gamepad.sThumbLX, ly = st.Gamepad.sThumbLY;
        constexpr SHORT dz = 12000;
        jint dirs = 0, btns = 0;
        if ((b & XINPUT_GAMEPAD_DPAD_RIGHT) || lx > dz) dirs |= 1;
        if ((b & XINPUT_GAMEPAD_DPAD_LEFT) || lx < -dz) dirs |= 2;
        if ((b & XINPUT_GAMEPAD_DPAD_UP) || ly > dz) dirs |= 4;
        if ((b & XINPUT_GAMEPAD_DPAD_DOWN) || ly < -dz) dirs |= 8;
        // Layout Nintendo: o A do Game Boy fica à direita (B do Xbox) e o B embaixo (A do Xbox).
        if (b & XINPUT_GAMEPAD_B) btns |= 1;
        if (b & XINPUT_GAMEPAD_A) btns |= 2;
        if (b & XINPUT_GAMEPAD_BACK) btns |= 4;
        if (b & XINPUT_GAMEPAD_START) btns |= 8;
        if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) btns |= 16;
        if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) btns |= 32;
        // Gatilhos e botões extras: 64 = avanço rápido (RT), 128 = voltar no tempo (LT),
        // 256 = turbo A (Y), 512 = turbo B (X).
        if (st.Gamepad.bRightTrigger > 100) btns |= 64;
        if (st.Gamepad.bLeftTrigger > 100) btns |= 128;
        if (b & XINPUT_GAMEPAD_Y) btns |= 256;
        if (b & XINPUT_GAMEPAD_X) btns |= 512;
        return (btns << 4) | dirs;
    }
    idleChecks = (idleChecks + 1) % 120;
#endif
    return -1;
}

JNIEXPORT void FN(shutdown)(JNIEnv*, jclass) {
    stopEmuThread();
    gAudio.stop();
}

} // extern "C"
