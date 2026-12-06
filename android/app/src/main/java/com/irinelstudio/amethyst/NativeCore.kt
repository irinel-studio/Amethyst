package com.irinelstudio.amethyst

object NativeCore {
    init {
        System.loadLibrary("amethyst")
    }

    external fun loadRom(rom: ByteArray, forceModel: Int)
    external fun loadGbaBios(bios: ByteArray?): Boolean
    external fun reset()
    external fun startLink(rom2: ByteArray, forceModel: Int)
    external fun stopLink()
    external fun setActiveLinkPlayer(player: Int)
    external fun reset2()
    external fun getSram2IfDirty(force: Boolean): ByteArray?
    external fun setSram2(sram: ByteArray)
    external fun getRtc2Data(): ByteArray?
    external fun setRtc2Data(rtc: ByteArray)
    external fun captureRgbaPip(): ByteArray?
    external fun setInput(dirsMask: Int, btnsMask: Int)
    external fun setDmgPalette(idx: Int)
    external fun setCustomDmgPalette(c0: Int, c1: Int, c2: Int, c3: Int)
    external fun setCheats(codes: Array<String>)
    external fun runFrame(skipRender: Boolean, mute: Boolean, vol: Float, ffMul: Int, lowAudioQ: Boolean)
    external fun syncEmuState(
        running: Boolean,
        mute: Boolean,
        vol: Float,
        ffMul: Int,
        slowMo: Boolean,
        lowAudioQ: Boolean,
        fsMode: Int,
        batSaver: Boolean,
        rewindOn: Boolean
    )
    external fun consumeFrameDelta(): Int
    external fun startAudio(bufferMode: Int): Boolean
    external fun stopAudio()
    external fun setAudioPaused(paused: Boolean)
    external fun setAudioFilter(mode: Int)
    external fun setGbaOptions(saveType: Int, forceRtc: Boolean)
    external fun setGbaIdleLoop(on: Boolean)
    external fun getSramIfDirty(force: Boolean): ByteArray?
    external fun setSram(sram: ByteArray)
    external fun getRtcData(): ByteArray?
    external fun setRtcData(rtc: ByteArray)
    external fun getCartInfo(): IntArray
    external fun saveState(): ByteArray?
    external fun loadState(state: ByteArray): Boolean
    // "Voltar no tempo": o histórico é guardado no lado nativo (veja rewind_buffer.hpp).
    external fun rewindStep(): Boolean
    external fun rewindClear()
    external fun captureRgba(): ByteArray?
    external fun glInit()
    external fun glResize(width: Int, height: Int)
    external fun glRender(linearFilter: Boolean, fxMask: Int, ghost: Float, bright: Float, contrast: Float, sat: Float)
    external fun glDestroy()

    // Gravador de vídeo interno (veja GameRecorder.kt e cpp/record_frame.hpp).
    external fun recordStart(): Int // devolve a taxa de amostragem do som
    external fun recordStop()
    external fun isEmuRunning(): Boolean
    external fun recordReadAudio(out: ShortArray, maxFrames: Int): Int
    external fun recordFillYuv(
        y: java.nio.ByteBuffer, yStride: Int,
        u: java.nio.ByteBuffer, v: java.nio.ByteBuffer, uvStride: Int, uvPixStride: Int,
        outW: Int, outH: Int, overlay: Int
    ): Boolean
}
