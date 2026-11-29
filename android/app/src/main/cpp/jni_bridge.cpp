#include <jni.h>
#include <mutex>
#include "gb_core.hpp"
#include "audio_engine.hpp"
#include "gl_renderer.hpp"

namespace {
GbCore gCore;
AudioEngine gAudio;
GlRenderer gGl;
std::mutex gMutex;
} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_loadRom(JNIEnv* env, jclass, jbyteArray romArr, jint forceModel) {
    std::lock_guard<std::mutex> lk(gMutex);
    jsize len = env->GetArrayLength(romArr);
    jbyte* ptr = env->GetByteArrayElements(romArr, nullptr);
    if (ptr) {
        gCore.loadRom(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len), forceModel);
        env->ReleaseByteArrayElements(romArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_reset(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.reset();
    gAudio.clear();
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setInput(JNIEnv*, jclass, jint dirsMask, jint btnsMask) {
    gCore.setInput(static_cast<uint8_t>(dirsMask), static_cast<uint8_t>(btnsMask));
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_setDmgPalette(JNIEnv*, jclass, jint idx) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.setDmgPalette(idx);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_runFrame(
    JNIEnv*, jclass, jboolean skipRender, jboolean mute, jfloat vol, jint ffMul, jboolean lowAudioQ) {
    std::lock_guard<std::mutex> lk(gMutex);
    gCore.runFrame(skipRender, &gAudio, mute, vol, ffMul, lowAudioQ);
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
        gCore.setSramData(reinterpret_cast<const uint8_t*>(ptr), static_cast<size_t>(len));
        env->ReleaseByteArrayElements(sramArr, ptr, JNI_ABORT);
    }
}

JNIEXPORT jbyteArray JNICALL
Java_com_irinelstudio_amethyst_NativeCore_saveState(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lk(gMutex);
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
    constexpr jsize sz = 160 * 144 * 4;
    jbyteArray arr = env->NewByteArray(sz);
    if (arr) {
        env->SetByteArrayRegion(arr, 0, sz, reinterpret_cast<const jbyte*>(gCore.framebuffer()));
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
Java_com_irinelstudio_amethyst_NativeCore_glRender(JNIEnv*, jclass, jboolean linearFilter, jint fxMask) {
    const uint32_t* fb = nullptr;
    {
        std::lock_guard<std::mutex> lk(gMutex);
        if (gCore.consumeFrameDirty()) {
            fb = gCore.framebuffer();
        }
    }
    gGl.render(fb, linearFilter, fxMask);
}

JNIEXPORT void JNICALL
Java_com_irinelstudio_amethyst_NativeCore_glDestroy(JNIEnv*, jclass) {
    gGl.destroy();
}

} // extern "C"
