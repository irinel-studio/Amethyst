#include <algorithm>
#include <cstring>
#include <jni.h>
#include <mutex>
#include "gb_core.hpp"
#include "gba_core.hpp"
#include "audio_engine.hpp"
#include "gl_renderer.hpp"

namespace {
GbCore gCore;
GbCore gCore2;
gba::GBA gGba;
AudioEngine gAudio;
GlRenderer gGl;
std::mutex gMutex;
bool gLinkActive = false;
int gActivePlayer = 0;
bool gIsGba = false;
bool gGbaFrameDirty = false;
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
        bool isGba = (forceModel == 3) || (sz >= 0xC0 && bytes[0xB2] == 0x96 && (bytes[3] == 0xEA || sz > 0x400000));
        if (isGba) {
            gLinkActive = false;
            std::vector<gba::u8> romVec(bytes, bytes + sz);
            gIsGba = gGba.load_rom(std::move(romVec));
            if (gIsGba) gGba.reset();
            gGbaFrameDirty = true;
        } else {
            gIsGba = false;
            gCore.loadRom(bytes, sz, forceModel);
        }
        env->ReleaseByteArrayElements(romArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_reset(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba) {
        gGba.reset();
        gGbaFrameDirty = true;
    } else {
        gCore.reset();
    }
    gAudio.clear();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setInput(JNIEnv*, jclass, jint dirsMask, jint btnsMask) {
    if (gIsGba) {
        uint16_t d = static_cast<uint16_t>((~dirsMask) & 0x0Fu);
        uint16_t b = static_cast<uint16_t>((~btnsMask) & 0x3Fu);
        uint16_t mask = static_cast<uint16_t>((b & 0x0Fu) | (d << 4) | ((b & 0x30u) << 4));
        gGba.set_keys(mask);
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
    jint buf[5] = {
        gIsGba ? 1 : gCore.getMbc(),
        gIsGba ? 0 : (gCore.hasRtc() ? 1 : 0),
        gIsGba ? 2 : (gCore.isCgb() ? 1 : 0),
        static_cast<jint>(gIsGba ? gGba.bus.rom.size() : gCore.getRomSize()),
        static_cast<jint>(gIsGba ? gGba.bus.sram.size() : gCore.getSramSize())
    };
    jintArray arr = env->NewIntArray(5);
    if (arr) env->SetIntArrayRegion(arr, 0, 5, buf);
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_runFrame(
    JNIEnv*, jclass, jboolean skipRender, jboolean mute, jfloat vol, jint ffMul, jboolean lowAudioQ) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba) {
        gGba.run_frame(&gAudio, mute, vol, ffMul, skipRender);
        if (!skipRender) gGbaFrameDirty = true;
    } else if (gLinkActive) {
        GbCore::runLinkFrame(gCore, gCore2, gActivePlayer, skipRender, &gAudio, mute, vol, ffMul, lowAudioQ);
    } else {
        gCore.runFrame(skipRender, &gAudio, mute, vol, ffMul, lowAudioQ);
    }
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_startAudio(JNIEnv*, jclass, jint bufferMode) {
    return gAudio.start(bufferMode) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_stopAudio(JNIEnv*, jclass) {
    gAudio.stop();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setAudioPaused(JNIEnv*, jclass, jboolean paused) {
    gAudio.setPaused(paused);
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_getSramIfDirty(JNIEnv* env, jclass, jboolean force) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba) {
        if (!force) return nullptr;
        size_t sz = gGba.bus.sram.size();
        jbyteArray arr = env->NewByteArray(static_cast<jsize>(sz));
        if (arr) {
            env->SetByteArrayRegion(arr, 0, static_cast<jsize>(sz), reinterpret_cast<const jbyte*>(gGba.bus.sram.data()));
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
        if (gIsGba) {
            size_t n = std::min(static_cast<size_t>(len), gGba.bus.sram.size());
            std::memcpy(gGba.bus.sram.data(), ptr, n);
        } else {
            gCore.setSramData(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        }
        env->ReleaseByteArrayElements(sramArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_saveState(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba) return nullptr;
    auto st = gCore.saveState();
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(st.size()));
    if (arr) {
        env->SetByteArrayRegion(arr, 0, static_cast<jsize>(st.size()), reinterpret_cast<const jbyte*>(st.data()));
    }
    return arr;
}

JNIEXPORT jboolean JNICALL
Java_com_irinelstudio_amethyst_NativeCore_loadState(JNIEnv* env, jclass, jbyteArray stateArr) {
    std::lock_guard<std::mutex> lk(gMutex);
    if (gIsGba) return JNI_FALSE;
    jsize len = env->GetArrayLength(stateArr);
    jbyte* ptr = env->GetByteArrayElements(stateArr, nullptr);
    bool ok = false;
    if (ptr) {
        ok = gCore.loadState(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(stateArr, ptr, JNI_ABORT);
    }
    gAudio.clear();
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_captureRgba(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    const jsize sz = gIsGba ? (gba::kScreenW * gba::kScreenH * 4) : (160 * 144 * 4);
    const uint32_t* src = gIsGba ? gGba.framebuffer() : gCore.framebuffer();
    jbyteArray arr = env->NewByteArray(sz);
    if (arr) {
        env->SetByteArrayRegion(arr, 0, sz, reinterpret_cast<const jbyte*>(src));
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glInit(JNIEnv*, jclass) {
    gGl.init();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glResize(JNIEnv*, jclass, jint w, jint h) {
    gGl.resize(w, h);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glRender(
    JNIEnv*, jclass, jboolean linearFilter, jint fxMask, jfloat ghost, jfloat bright, jfloat contrast, jfloat sat) {
    const uint32_t* fb = nullptr;
    int fbW = 160;
    int fbH = 144;
    {
        std::lock_guard<std::mutex> lk(gMutex);
        if (gIsGba) {
            fbW = gba::kScreenW;
            fbH = gba::kScreenH;
            if (gGbaFrameDirty) {
                gGbaFrameDirty = false;
                fb = gGba.framebuffer();
            }
        } else {
            GbCore& active = (gLinkActive && gActivePlayer == 1) ? gCore2 : gCore;
            if (active.consumeFrameDirty()) {
                fb = active.framebuffer();
            }
        }
    }
    gGl.render(fb, fbW, fbH, linearFilter, fxMask, ghost, bright, contrast, sat);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glDestroy(JNIEnv*, jclass) {
    gGl.destroy();
}

} // extern "C"
