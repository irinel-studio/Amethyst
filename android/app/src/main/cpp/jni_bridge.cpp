#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <jni.h>
#include <mutex>
#include <sys/resource.h>
#include <thread>
#include <vector>
#include "gb_core.hpp"
#include "gba_core.hpp"
#include "snes_core.hpp"
#include "sms_core.hpp"
#include "audio_engine.hpp"
#include "gl_renderer.hpp"
#include "record_frame.hpp"
#include "rewind_buffer.hpp"
#include "triple_video_buffer.hpp"
#include "vsync_clock.hpp"

namespace {
GbCore gCore;
GbCore gCore2;
gba::GBA gGba;
snes::Snes gSnes;
sms::Sms gSms;
AudioEngine gAudio;
GlRenderer gGl;
TripleVideoBuffer gTripleVideo;
RecordFrame gRecFrame;          // último quadro para o gravador de vídeo
std::mutex gMutex;
std::thread gEmuThread;
bool gLinkActive = false;
int gActivePlayer = 0;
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
std::atomic<bool> gEmuLowAudioQ{true};
std::atomic<int> gEmuFsMode{0};
std::atomic<bool> gEmuBatSaver{false};
std::atomic<uint16_t> gGbaKeys{0};
std::atomic<bool> gRewindOn{false};
std::atomic<bool> gGbaIdleLoop{true};
VsyncClock gVsync;                       // ritmo da tela (tick() vem do glRender)
std::atomic<bool> gFrameInFlight{false}; // a EmuThread está fazendo o quadro pedido pelo último vsync
RewindBuffer gRewind;          // protegido por gMutex
int gRewindFrames = 0;         // protegido por gMutex
constexpr int kRewindEvery = 45; // um estado a cada 45 quadros (~0,75 s)

// Guarda um estado para o "voltar no tempo". Chamar com gMutex travado.
void captureRewindLocked() {
    std::vector<uint8_t>& slot = gRewind.beginPush();
    if (gIsSms) gSms.save_state_into(slot);
    else if (gIsSnes) gSnes.save_state_into(slot);
    else if (gIsGba) gGba.save_state_into(slot);
    else gCore.saveStateInto(slot);
    if (!slot.empty()) gRewind.commitPush();
}

void emuThreadLoop() {
    setpriority(PRIO_PROCESS, 0, -4);
    using clock = std::chrono::steady_clock;
    auto nextFrameAt = clock::now();
    uint32_t frameIdx = 0;
    int autoSkipStreak = 0; // quadros seguidos pulados pelo "Pular quadros: Auto"
    bool lastBehind = false;
    bool vsPrimed = false;   // vsNext já foi alinhado com a contagem de vsync
    uint64_t vsNext = 0;     // vsync em que o próximo quadro deve rodar

    while (!gEmuThreadQuit.load(std::memory_order_acquire)) {
        if (!gEmuRunning.load(std::memory_order_acquire)) {
            nextFrameAt = clock::now();
            vsPrimed = false;
            gFrameInFlight.store(false, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            continue;
        }

        const int ffMul = std::max(1, gEmuFfMul.load(std::memory_order_relaxed));
        const bool slow = gEmuSlow.load(std::memory_order_relaxed) && ffMul == 1;
        const bool mute = gEmuMute.load(std::memory_order_relaxed);
        const float vol = gEmuVol.load(std::memory_order_relaxed);
        const bool lowAudioQ = gEmuLowAudioQ.load(std::memory_order_relaxed);
        const int fsMode = gEmuFsMode.load(std::memory_order_relaxed);
        const bool batSaver = gEmuBatSaver.load(std::memory_order_relaxed);

        // Ritmo dos quadros. Antes era o consumo do som (AAudio) que mandava; como o som é consumido em
        // blocos, os quadros saíam em rajadas fora de fase com a tela e o jogo dava trancos (sobretudo em
        // telas de 120 Hz). Agora: com a tela a 60/120 Hz, um quadro do jogo por vsync (imagem lisa);
        // senão, relógio fixo de 59,73 Hz. O som se ajusta sozinho (rateCorrection, ±1%) nos dois casos.
        bool behind = false; // o emulador está atrasado em relação à tela/tempo real (celular fraco)
        // SNES PAL (50 Hz) não trava em tela de 60 Hz: usa o relógio comum.
        const bool palRate = (gIsSnes.load(std::memory_order_relaxed) && gSnes.is_pal()) ||
                             (gIsSms.load(std::memory_order_relaxed) && gSms.is_pal());
        const int vsDiv = (slow || palRate) ? 0 : gVsync.divisor();
        if (vsDiv > 0) {
            const auto framePeriod = std::chrono::nanoseconds(static_cast<int64_t>(gVsync.periodNs() * vsDiv));
            uint64_t tc = gVsync.count();
            if (!vsPrimed) {
                vsNext = tc + static_cast<uint64_t>(vsDiv);
                vsPrimed = true;
            }
            if (tc < vsNext) {
                if (!gVsync.waitUntil(vsNext, framePeriod * 3)) {
                    if (!gEmuRunning.load(std::memory_order_acquire)) continue; // pausou durante a espera
                    // A tela parou de desenhar por um momento (GPU ocupada): segue pelo relógio
                    // para o som não engasgar, e realinha com a tela quando ela voltar.
                    vsNext = gVsync.count() + static_cast<uint64_t>(vsDiv);
                    behind = true;
                } else {
                    continue; // volta ao topo: confere pausa/estado antes de rodar o quadro
                }
            } else {
                vsNext += static_cast<uint64_t>(vsDiv);
                if (tc >= vsNext + static_cast<uint64_t>(vsDiv) * 3) {
                    vsNext = tc + static_cast<uint64_t>(vsDiv); // atrasou demais: não tenta recuperar tudo
                }
                behind = tc >= vsNext; // ainda há vsync acumulado: o celular não deu conta de um quadro
            }
            nextFrameAt = clock::now();
            gFrameInFlight.store(!behind && ffMul == 1, std::memory_order_release);
        } else {
            vsPrimed = false;
            const double factor = slow ? 0.5 : 1.0;
            const double hz = gIsSms.load(std::memory_order_relaxed) ? gSms.frame_rate()
                            : gIsSnes.load(std::memory_order_relaxed) ? gSnes.frame_rate() : 59.7275;
            const auto frameDur = std::chrono::duration_cast<clock::duration>(
                std::chrono::duration<double, std::milli>((1000.0 / hz) / factor));
            auto now = clock::now();
            if (now < nextFrameAt) {
                auto rem = nextFrameAt - now;
                if (rem > std::chrono::milliseconds(1)) {
                    std::this_thread::sleep_for(rem - std::chrono::microseconds(400));
                }
                continue;
            }
            nextFrameAt += frameDur;
            behind = now > nextFrameAt + frameDur; // atrasado mais de 2 quadros
            if (now - nextFrameAt > frameDur * 3) {
                nextFrameAt = now + frameDur;
            }
        }
        bool baseSkipRender = false;
        if (ffMul == 1) {
            if (batSaver && (frameIdx & 1u)) baseSkipRender = true;
            else if (fsMode == 2 && (frameIdx & 1u)) baseSkipRender = true;
            else if (fsMode == 3 && (frameIdx % 3u) != 0u) baseSkipRender = true;
            else if (fsMode == 1 && behind && lastBehind && autoSkipStreak < 3) baseSkipRender = true;
            // "Auto" (padrão): só pula o desenho quando o celular não está dando conta,
            // e nunca mais de 3 quadros seguidos, para a imagem não congelar.
            autoSkipStreak = (fsMode == 1 && baseSkipRender) ? autoSkipStreak + 1 : 0;
            lastBehind = behind; // precisa estar atrasado 2 vezes seguidas (evita pular por um soluço)
        }
        ++frameIdx;

        bool publish = false;
        int pubW = 160, pubH = 144;
        {
            std::lock_guard<std::mutex> lk(gMutex);
            const int subSteps = std::min(10, ffMul);
            for (int sub = 0; sub < subSteps; ++sub) {
                const bool isLastSub = (sub == subSteps - 1);
                const bool skipRender = (ffMul > 1) ? !isLastSub : baseSkipRender;
                // No Fast Forward, emite áudio 1x normal apenas quando o buffer precisa ou no último sub-frame,
                // evitando som acelerado/cortado e mantendo as músicas no ritmo normal enquanto o jogo acelera até 10x.
                const bool wantAudio = !mute && (ffMul == 1 ||
                    (gAudio.isActive() ? (gAudio.available() < gAudio.prebufferFrames() + 300) : isLastSub));
                const bool subMute = !wantAudio;

                if (gIsSms) {
                    gSms.set_keys(gSmsKeys.load(std::memory_order_relaxed));
                    gSms.run_frame(&gAudio, subMute, vol, skipRender);
                    if (!skipRender) {
                        const int sw = gSms.width(), sh = gSms.height();
                        std::memcpy(gTripleVideo.writeBuffer(), gSms.framebuffer(), static_cast<size_t>(sw) * sh * sizeof(uint32_t));
                        pubW = sw;
                        pubH = sh;
                        publish = true;
                    }
                } else if (gIsSnes) {
                    gSnes.set_keys(gSnesKeys.load(std::memory_order_relaxed));
                    gSnes.run_frame(&gAudio, subMute, vol, skipRender);
                    if (!skipRender) {
                        std::memcpy(gTripleVideo.writeBuffer(), gSnes.framebuffer(), snes::kScreenW * snes::kScreenH * sizeof(uint32_t));
                        pubW = snes::kScreenW;
                        pubH = snes::kScreenH;
                        publish = true;
                    }
                } else if (gIsGba) {
                    gGba.set_idle_loop(gGbaIdleLoop.load(std::memory_order_relaxed));
                    gGba.set_keys(gGbaKeys.load(std::memory_order_relaxed));
                    gGba.run_frame(&gAudio, subMute, vol, 1, skipRender);
                    if (!skipRender) {
                        std::memcpy(gTripleVideo.writeBuffer(), gGba.framebuffer(), gba::kScreenW * gba::kScreenH * sizeof(uint32_t));
                        pubW = gba::kScreenW;
                        pubH = gba::kScreenH;
                        publish = true;
                    }
                } else if (gLinkActive) {
                    GbCore::runLinkFrame(gCore, gCore2, gActivePlayer, skipRender, &gAudio, subMute, vol, 1, lowAudioQ);
                    if (!skipRender) {
                        GbCore& active = (gActivePlayer == 1) ? gCore2 : gCore;
                        std::memcpy(gTripleVideo.writeBuffer(), active.framebuffer(), 160 * 144 * sizeof(uint32_t));
                        pubW = 160;
                        pubH = 144;
                        publish = true;
                    }
                } else {
                    gCore.runFrame(skipRender, &gAudio, subMute, vol, 1, lowAudioQ);
                    if (!skipRender) {
                        std::memcpy(gTripleVideo.writeBuffer(), gCore.framebuffer(), 160 * 144 * sizeof(uint32_t));
                        pubW = 160;
                        pubH = 144;
                        publish = true;
                    }
                }
            }
            // Histórico do "voltar no tempo": só em velocidade normal, como antes.
            if (ffMul == 1 && gRewindOn.load(std::memory_order_relaxed) && ++gRewindFrames >= kRewindEvery) {
                gRewindFrames = 0;
                captureRewindLocked();
            }
        }
        if (publish) {
            if (gRecFrame.on.load(std::memory_order_relaxed)) gRecFrame.store(gTripleVideo.writeBuffer(), pubW, pubH);
            gTripleVideo.publishWrite(pubW, pubH);
        }
        gFrameInFlight.store(false, std::memory_order_release);
    }
    gFrameInFlight.store(false, std::memory_order_release);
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
        gVsync.wake();
        gEmuThread.join();
    }
    gEmuThreadQuit.store(false, std::memory_order_release);
}
} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_loadRom(JNIEnv* env, jclass, jbyteArray romArr, jint forceModel) {
    std::lock_guard<std::mutex> lk(gMutex);
    jsize len = env->GetArrayLength(romArr);
    jbyte* ptr = env->GetByteArrayElements(romArr, nullptr);
    if (ptr) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(ptr);
        const size_t sz = static_cast<size_t>(len);
        const bool isSms = (forceModel >= 5 && forceModel <= 8);   // 5 SMS, 6 GG, 7 SMS PAL, 8 SG-1000
        const bool isSnes = (forceModel == 4);
        bool isGba = !isSnes && !isSms && ((forceModel == 3) || (sz >= 0xC0 && bytes[0xB2] == 0x96 && (bytes[3] == 0xEA || sz > 0x400000)));
        gIsSnes = false;
        gIsSms = false;
        if (isSms) {
            gLinkActive = false;
            gIsGba = false;
            gIsSms = gSms.load_rom(bytes, sz, forceModel == 6, forceModel == 7, forceModel == 8);
            if (gIsSms) gTripleVideo.resetSize(gSms.width(), gSms.height());
        } else if (isSnes) {
            gLinkActive = false;
            gIsGba = false;
            gIsSnes = gSnes.load_rom(bytes, sz);
            gTripleVideo.resetSize(snes::kScreenW, snes::kScreenH);
        } else if (isGba) {
            gLinkActive = false;
            std::vector<gba::u8> romVec(bytes, bytes + sz);
            gIsGba = gGba.load_rom(std::move(romVec));
            if (gIsGba) gGba.reset();
            gTripleVideo.resetSize(gba::kScreenW, gba::kScreenH);
        } else {
            gIsGba = false;
            gCore.loadRom(bytes, sz, forceModel);
            gTripleVideo.resetSize(160, 144);
        }
        env->ReleaseByteArrayElements(romArr, ptr, JNI_ABORT);
    }
    gRewind.clear();
    gRewindFrames = 0;
    ensureEmuThreadStarted();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_reset(JNIEnv*, jclass) {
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

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setInput(JNIEnv*, jclass, jint dirsMask, jint btnsMask) {
    gRecFrame.inputMask.store(((~static_cast<uint32_t>(dirsMask)) & 0x0Fu) | (((~static_cast<uint32_t>(btnsMask)) & 0x3Fu) << 4),
                              std::memory_order_relaxed);
    if (gIsSms) {
        // dirs: bit0 direita, 1 esquerda, 2 cima, 3 baixo; btns: 0 A (botão 1), 1 B (botão 2), 3 Start (Pause / Start do Game Gear)
        const uint32_t d = (~static_cast<uint32_t>(dirsMask)) & 0x0Fu;
        const uint32_t b = (~static_cast<uint32_t>(btnsMask)) & 0xFFu;
        uint16_t m = 0;
        if (d & 1) m |= sms::Key::Right;
        if (d & 2) m |= sms::Key::Left;
        if (d & 4) m |= sms::Key::Up;
        if (d & 8) m |= sms::Key::Down;
        if (b & 1) m |= sms::Key::B1;
        if (b & 2) m |= sms::Key::B2;
        if (b & 8) m |= sms::Key::Start;
        gSmsKeys.store(m, std::memory_order_relaxed);
        return;
    }
    if (gIsSnes) {
        // dirs: bit0 direita, 1 esquerda, 2 cima, 3 baixo; btns: 0 A, 1 B, 2 Select, 3 Start, 4 R, 5 L, 6 X, 7 Y
        const uint32_t d = (~static_cast<uint32_t>(dirsMask)) & 0x0Fu;
        const uint32_t b = (~static_cast<uint32_t>(btnsMask)) & 0xFFu;
        uint16_t m = 0;
        if (d & 1) m |= snes::Key::Right;
        if (d & 2) m |= snes::Key::Left;
        if (d & 4) m |= snes::Key::Up;
        if (d & 8) m |= snes::Key::Down;
        if (b & 1) m |= snes::Key::A;
        if (b & 2) m |= snes::Key::B;
        if (b & 4) m |= snes::Key::Select;
        if (b & 8) m |= snes::Key::Start;
        if (b & 16) m |= snes::Key::R;
        if (b & 32) m |= snes::Key::L;
        if (b & 64) m |= snes::Key::X;
        if (b & 128) m |= snes::Key::Y;
        gSnesKeys.store(m, std::memory_order_relaxed);
        return;
    }
    if (gIsGba) {
        uint16_t d = static_cast<uint16_t>((~dirsMask) & 0x0Fu);
        uint16_t b = static_cast<uint16_t>((~btnsMask) & 0x3Fu);
        uint16_t mask = static_cast<uint16_t>((b & 0x0Fu) | (d << 4) | ((b & 0x30u) << 4));
        gGbaKeys.store(mask, std::memory_order_relaxed);
        return;
    }
    if (gLinkActive && gActivePlayer == 1) {
        gCore2.setInput(static_cast<uint8_t>(dirsMask), static_cast<uint8_t>(btnsMask));
        gCore.setInput(15, 15);
    } else {
        gCore.setInput(static_cast<uint8_t>(dirsMask), static_cast<uint8_t>(btnsMask));
        if (gLinkActive) gCore2.setInput(15, 15);
    }
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_startLink(JNIEnv* env, jclass, jbyteArray rom2Arr, jint forceModel) {
    std::lock_guard<std::mutex> lk(gMutex);
    jsize len = env->GetArrayLength(rom2Arr);
    jbyte* ptr = env->GetByteArrayElements(rom2Arr, nullptr);
    if (ptr) {
        gCore2.loadRom(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len), forceModel);
        env->ReleaseByteArrayElements(rom2Arr, ptr, JNI_ABORT);
    }
    gCore.setLinkPeer(&gCore2);
    gCore2.setLinkPeer(&gCore);
    gLinkActive = true;
    gActivePlayer = 0;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_stopLink(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.setLinkPeer(nullptr);
    gCore2.setLinkPeer(nullptr);
    gLinkActive = false;
    gActivePlayer = 0;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setActiveLinkPlayer(JNIEnv*, jclass, jint player) {
    std::lock_guard<std::mutex> lk(gMutex);
    gActivePlayer = (player == 1) ? 1 : 0;
    gCore.setInput(15, 15);
    gCore2.setInput(15, 15);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_reset2(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore2.reset();
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_getSram2IfDirty(JNIEnv* env, jclass, jboolean force) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!force && !gCore2.isEramDirty()) return nullptr;
    size_t sz = gCore2.getSramSize();
    if (!sz) return nullptr;
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(sz));
    if (arr) {
        env->SetByteArrayRegion(arr, 0, static_cast<jsize>(sz), reinterpret_cast<const jbyte*>(gCore2.getSramData()));
        gCore2.clearEramDirty();
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setSram2(JNIEnv* env, jclass, jbyteArray sramArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    jsize len = env->GetArrayLength(sramArr);
    jbyte* ptr = env->GetByteArrayElements(sramArr, nullptr);
    if (ptr) {
        gCore2.setSramData(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(sramArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_getRtc2Data(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!gCore2.hasRtc()) return nullptr;
    auto rtc = gCore2.getRtcData();
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(rtc.size()));
    if (arr) env->SetByteArrayRegion(arr, 0, static_cast<jsize>(rtc.size()), reinterpret_cast<const jbyte*>(rtc.data()));
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setRtc2Data(JNIEnv* env, jclass, jbyteArray rtcArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!rtcArr) return;
    jsize len = env->GetArrayLength(rtcArr);
    jbyte* ptr = env->GetByteArrayElements(rtcArr, nullptr);
    if (ptr) {
        gCore2.setRtcData(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(rtcArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_captureRgbaPip(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!gLinkActive) return nullptr;
    constexpr jsize sz = 160 * 144 * 4;
    jbyteArray arr = env->NewByteArray(sz);
    if (arr) {
        const uint32_t* src = (gActivePlayer == 0) ? gCore2.framebuffer() : gCore.framebuffer();
        env->SetByteArrayRegion(arr, 0, sz, reinterpret_cast<const jbyte*>(src));
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setDmgPalette(JNIEnv*, jclass, jint idx) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.setDmgPalette(idx);
    gCore2.setDmgPalette(idx);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setCustomDmgPalette(JNIEnv*, jclass, jint c0, jint c1, jint c2, jint c3) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.setCustomDmgPalette(static_cast<uint32_t>(c0), static_cast<uint32_t>(c1), static_cast<uint32_t>(c2), static_cast<uint32_t>(c3));
    gCore2.setCustomDmgPalette(static_cast<uint32_t>(c0), static_cast<uint32_t>(c1), static_cast<uint32_t>(c2), static_cast<uint32_t>(c3));
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setCheats(JNIEnv* env, jclass, jobjectArray codes) {
    std::lock_guard<std::mutex> lk(gMutex);
    std::vector<std::string> list;
    if (codes) {
        jsize n = env->GetArrayLength(codes);
        for (jsize i = 0; i < n; ++i) {
            auto jstr = static_cast<jstring>(env->GetObjectArrayElement(codes, i));
            if (jstr) {
                const char* utf = env->GetStringUTFChars(jstr, nullptr);
                if (utf) {
                    list.emplace_back(utf);
                    env->ReleaseStringUTFChars(jstr, utf);
                }
                env->DeleteLocalRef(jstr);
            }
        }
    }
    gCore.setCheats(list);
    gGba.set_cheats(list);
    gSnes.set_cheats(list);
    gSms.set_cheats(list);
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_getRtcData(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!gCore.hasRtc()) return nullptr;
    auto rtc = gCore.getRtcData();
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(rtc.size()));
    if (arr) {
        env->SetByteArrayRegion(arr, 0, static_cast<jsize>(rtc.size()), reinterpret_cast<const jbyte*>(rtc.data()));
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setRtcData(JNIEnv* env, jclass, jbyteArray rtcArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!rtcArr) return;
    jsize len = env->GetArrayLength(rtcArr);
    jbyte* ptr = env->GetByteArrayElements(rtcArr, nullptr);
    if (ptr) {
        gCore.setRtcData(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(rtcArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT jintArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_getCartInfo(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsSms) {
        jint sb[5] = { gSms.mapper(), 0, gSms.is_gg() ? 6 : gSms.is_sg() ? 8 : 5, static_cast<jint>(gSms.rom_size()), static_cast<jint>(gSms.save_size()) };
        jintArray a = env->NewIntArray(5);
        if (a) env->SetIntArrayRegion(a, 0, 5, sb);
        return a;
    }
    if (gIsSnes) {
        jint sb[5] = { gSnes.map_mode(), 0, 4, static_cast<jint>(gSnes.rom_size()), static_cast<jint>(gSnes.save_size()) };
        jintArray a = env->NewIntArray(5);
        if (a) env->SetIntArrayRegion(a, 0, 5, sb);
        return a;
    }
    jint gbaSavKind = gGba.bus.has_eeprom() ? 4 : (gGba.bus.save_kind == 2 ? 3 : (gGba.bus.save_kind == 1 ? 2 : 1));
    jint buf[5] = {
        gIsGba ? gbaSavKind : gCore.getMbc(),
        gIsGba ? (gGba.bus.has_rtc ? 1 : 0) : (gCore.hasRtc() ? 1 : 0),
        gIsGba ? 2 : (gCore.isCgb() ? 1 : 0),
        static_cast<jint>(gIsGba ? gGba.bus.rom.size() : gCore.getRomSize()),
        static_cast<jint>(gIsGba ? gGba.bus.save_size() : gCore.getSramSize())
    };
    jintArray arr = env->NewIntArray(5);
    if (arr) env->SetIntArrayRegion(arr, 0, 5, buf);
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_runFrame(
    JNIEnv*, jclass, jboolean, jboolean, jfloat, jint, jboolean) {
    // Execução movida para a EmuThread dedicada (Audio Master Clock).
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_syncEmuState(
    JNIEnv*, jclass, jboolean running, jboolean mute, jfloat vol, jint ffMul, jboolean slowMo, jboolean lowAudioQ, jint fsMode, jboolean batSaver,
    jboolean rewindOn) {
    gRewindOn.store(rewindOn, std::memory_order_relaxed);
    gEmuMute.store(mute, std::memory_order_relaxed);
    gEmuVol.store(vol, std::memory_order_relaxed);
    gEmuFfMul.store(ffMul, std::memory_order_relaxed);
    gEmuSlow.store(slowMo, std::memory_order_relaxed);
    gEmuLowAudioQ.store(lowAudioQ, std::memory_order_relaxed);
    gEmuFsMode.store(fsMode, std::memory_order_relaxed);
    gEmuBatSaver.store(batSaver, std::memory_order_relaxed);
    gEmuRunning.store(running, std::memory_order_release);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setGbaIdleLoop(JNIEnv*, jclass, jboolean on) {
    gGbaIdleLoop.store(on, std::memory_order_relaxed);
}

JNIEXPORT jint JNICALL
Java_com_irinelstudio_amethyst_NativeCore_consumeFrameDelta(JNIEnv*, jclass) {
    return gTripleVideo.consumeFrameDelta();
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_startAudio(JNIEnv*, jclass, jint bufferMode) {
    return gAudio.start(bufferMode) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_stopAudio(JNIEnv*, jclass) {
    stopEmuThread();
    gAudio.stop();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setAudioPaused(JNIEnv*, jclass, jboolean paused) {
    gAudio.setPaused(paused);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setAudioFilter(JNIEnv*, jclass, jint mode) {
    gGba.set_audio_filter(mode);
    gSnes.set_audio_filter(mode);
    gSms.set_audio_filter(mode);
    gCore.setAudioFilter(mode);
    gCore2.setAudioFilter(mode);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setGbaOptions(JNIEnv*, jclass, jint saveType, jboolean forceRtc) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba) {
        if (saveType > 0) gGba.bus.apply_save_override(saveType);
        if (forceRtc) gGba.bus.has_rtc = true;
    }
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_getSramIfDirty(JNIEnv* env, jclass, jboolean force) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsSms) {
        if (!force && !gSms.save_dirty()) return nullptr;
        const size_t sz = gSms.save_size();
        if (!sz) return nullptr;
        jbyteArray arr = env->NewByteArray(static_cast<jsize>(sz));
        if (arr) {
            env->SetByteArrayRegion(arr, 0, static_cast<jsize>(sz), reinterpret_cast<const jbyte*>(gSms.save_data()));
            gSms.clear_save_dirty();
        }
        return arr;
    }
    if (gIsSnes) {
        if (!force && !gSnes.save_dirty()) return nullptr;
        const size_t sz = gSnes.save_size();
        if (!sz) return nullptr;
        jbyteArray arr = env->NewByteArray(static_cast<jsize>(sz));
        if (arr) {
            env->SetByteArrayRegion(arr, 0, static_cast<jsize>(sz), reinterpret_cast<const jbyte*>(gSnes.save_data()));
            gSnes.clear_save_dirty();
        }
        return arr;
    }
    if (gIsGba) {
        if (!force && !gGba.bus.save_dirty) return nullptr;
        size_t sz = gGba.bus.save_size();
        const uint8_t* src = gGba.bus.save_data();
        if (!sz || !src) return nullptr;
        jbyteArray arr = env->NewByteArray(static_cast<jsize>(sz));
        if (arr) {
            env->SetByteArrayRegion(arr, 0, static_cast<jsize>(sz), reinterpret_cast<const jbyte*>(src));
            gGba.bus.save_dirty = false;
        }
        return arr;
    }
    if (!force && !gCore.isEramDirty()) return nullptr;
    size_t sz = gCore.getSramSize();
    if (!sz) return nullptr;
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(sz));
    if (arr) {
        env->SetByteArrayRegion(arr, 0, static_cast<jsize>(sz), reinterpret_cast<const jbyte*>(gCore.getSramData()));
        gCore.clearEramDirty();
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setSram(JNIEnv* env, jclass, jbyteArray sramArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    jsize len = env->GetArrayLength(sramArr);
    jbyte* ptr = env->GetByteArrayElements(sramArr, nullptr);
    if (ptr) {
        if (gIsSms) {
            gSms.load_save_data(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        } else if (gIsSnes) {
            gSnes.load_save_data(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        } else if (gIsGba) {
            gGba.bus.load_save_data(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        } else {
            gCore.setSramData(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        }
        env->ReleaseByteArrayElements(sramArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_saveState(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    auto st = gIsSms ? gSms.save_state() : gIsSnes ? gSnes.save_state() : (gIsGba ? gGba.save_state() : gCore.saveState());
    if (st.empty()) return nullptr;
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(st.size()));
    if (arr) {
        env->SetByteArrayRegion(arr, 0, static_cast<jsize>(st.size()), reinterpret_cast<const jbyte*>(st.data()));
    }
    return arr;
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_loadState(JNIEnv* env, jclass, jbyteArray stateArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    jsize len = env->GetArrayLength(stateArr);
    jbyte* ptr = env->GetByteArrayElements(stateArr, nullptr);
    bool ok = false;
    if (ptr) {
        ok = gIsSms ? gSms.load_state(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len))
            : gIsSnes ? gSnes.load_state(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len))
            : gIsGba
            ? gGba.load_state(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len))
            : gCore.loadState(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(stateArr, ptr, JNI_ABORT);
    }
    gAudio.clear();
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_rewindClear(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    gRewind.clear();
    gRewindFrames = 0;
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_rewindStep(JNIEnv*, jclass) {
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

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_loadGbaBios(JNIEnv* env, jclass, jbyteArray biosArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (!biosArr) { gGba.bus.bios_loaded = false; return JNI_TRUE; }
    jsize len = env->GetArrayLength(biosArr);
    if (len != 0x4000) return JNI_FALSE;
    jbyte* ptr = env->GetByteArrayElements(biosArr, nullptr);
    bool ok = false;
    if (ptr) {
        std::vector<gba::u8> v(reinterpret_cast<const gba::u8*>(ptr), reinterpret_cast<const gba::u8*>(ptr) + len);
        ok = gGba.bus.load_bios(v);
        env->ReleaseByteArrayElements(biosArr, ptr, JNI_ABORT);
    }
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_captureRgba(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    const jsize sz = gIsSms ? (sms::kScreenW * sms::kMaxH * 4)   /* sempre o maior quadro: o Kotlin lê só o que precisa */ : gIsSnes ? (snes::kScreenW * snes::kScreenH * 4) : gIsGba ? (gba::kScreenW * gba::kScreenH * 4) : (160 * 144 * 4);
    const uint32_t* src = gIsSms ? gSms.framebuffer() : gIsSnes ? gSnes.framebuffer() : gIsGba ? gGba.framebuffer() : gCore.framebuffer();
    jbyteArray arr = env->NewByteArray(sz);
    if (arr) {
        env->SetByteArrayRegion(arr, 0, sz, reinterpret_cast<const jbyte*>(src));
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glInit(JNIEnv*, jclass) {
    gGl.init();
    gTripleVideo.requestRedraw();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glResize(JNIEnv*, jclass, jint w, jint h) {
    gGl.resize(w, h);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glRender(
    JNIEnv*, jclass, jint filterMode, jint fxMask, jfloat ghost, jfloat bright, jfloat contrast, jfloat sat) {
    // Se o quadro pedido no vsync anterior ainda está saindo (vsyncs muito colados), espera um pouco
    // por ele em vez de repetir a imagem velha agora e pular a nova no próximo vsync.
    if (gFrameInFlight.load(std::memory_order_acquire)) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(6);
        while (gFrameInFlight.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < until) {
            std::this_thread::sleep_for(std::chrono::microseconds(150));
        }
    }
    // Avisa a EmuThread de que a tela andou um quadro (ela roda o próximo quadro do jogo agora).
    gVsync.tick();
    // Lock-free: pega o último frame publicado pela EmuThread ou pula o upload se nenhum novo frame ficou pronto.
    int fbW = 160;
    int fbH = 144;
    const uint32_t* fb = gTripleVideo.acquireReadIfUpdated(fbW, fbH);
    {
        // A correção de cor LCD vai para as paletas dos núcleos (poucas cores, uma vez por mudança),
        // e a GPU fica no shader rápido quando não há outro efeito ligado.
        const bool lcd = (fxMask & 4) != 0;
        gCore.setLcdColor(lcd);
        gCore2.setLcdColor(lcd);
        gGba.set_lcd_color(lcd);
        gSnes.set_lcd_color(lcd);
        gSms.set_lcd_color(lcd);
        fxMask &= ~4;
    }
    // O gravador de vídeo usa o mesmo visual da tela.
    gRecFrame.setLook(filterMode, fxMask, ghost, bright, contrast, sat);
    gGl.render(fb, fbW, fbH, filterMode, fxMask, ghost, bright, contrast, sat);
}

// ---------- Gravador de vídeo interno ----------

JNIEXPORT jint JNICALL
Java_com_irinelstudio_amethyst_NativeCore_recordStart(JNIEnv*, jclass) {
    {
        // Começa do quadro que está na tela agora, para o vídeo não abrir preto.
        std::lock_guard<std::mutex> lk(gMutex);
        if (gIsSms) gRecFrame.store(gSms.framebuffer(), gSms.width(), gSms.height());
        else if (gIsSnes) gRecFrame.store(gSnes.framebuffer(), snes::kScreenW, snes::kScreenH);
        else if (gIsGba) gRecFrame.store(gGba.framebuffer(), gba::kScreenW, gba::kScreenH);
        else gRecFrame.store(((gLinkActive && gActivePlayer == 1) ? gCore2 : gCore).framebuffer(), 160, 144);
    }
    gRecFrame.on.store(true, std::memory_order_release);
    gAudio.setRecording(true);
    return gAudio.sampleRate();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_recordStop(JNIEnv*, jclass) {
    gRecFrame.on.store(false, std::memory_order_release);
    gAudio.setRecording(false);
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_isEmuRunning(JNIEnv*, jclass) {
    return gEmuRunning.load(std::memory_order_acquire) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_irinelstudio_amethyst_NativeCore_recordReadAudio(JNIEnv* env, jclass, jshortArray out, jint maxFrames) {
    const jsize cap = env->GetArrayLength(out) / 2;
    const int n = std::max(0, std::min<int>(maxFrames, cap));
    std::vector<int16_t> tmp(static_cast<size_t>(n) * 2);
    const int got = gAudio.readRecording(tmp.data(), n);
    if (got > 0) env->SetShortArrayRegion(out, 0, got * 2, reinterpret_cast<const jshort*>(tmp.data()));
    return got;
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_recordFillYuv(
    JNIEnv* env, jclass, jobject yBuf, jint yStride, jobject uBuf, jobject vBuf, jint uvStride, jint uvPixStride,
    jint outW, jint outH, jint overlay) {
    auto* y = static_cast<uint8_t*>(env->GetDirectBufferAddress(yBuf));
    auto* u = static_cast<uint8_t*>(env->GetDirectBufferAddress(uBuf));
    auto* v = static_cast<uint8_t*>(env->GetDirectBufferAddress(vBuf));
    if (!y || !u || !v) return JNI_FALSE;
    const jlong yCap = env->GetDirectBufferCapacity(yBuf);
    const jlong uCap = env->GetDirectBufferCapacity(uBuf);
    const jlong vCap = env->GetDirectBufferCapacity(vBuf);
    if (yCap <= 0 || uCap <= 0 || vCap <= 0) return JNI_FALSE;
    return gRecFrame.fillYuv(y, yStride, static_cast<size_t>(yCap), u, v, uvStride, uvPixStride,
                             static_cast<size_t>(uCap), static_cast<size_t>(vCap), outW, outH, overlay, gIsGba.load() || gIsSnes.load())
        ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glDestroy(JNIEnv*, jclass) {
    gGl.destroy();
}

} // extern "C"
