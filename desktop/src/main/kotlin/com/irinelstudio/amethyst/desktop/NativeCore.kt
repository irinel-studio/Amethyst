package com.irinelstudio.amethyst.desktop

import java.io.File

/**
 * Ponte com a amethyst.dll (núcleos GB/GBC/GBA em C++, os mesmos do Android).
 * As funções ficam em desktop/native/desktop_bridge.cpp.
 */
object NativeCore {
    init {
        loadLibrary()
    }

    private fun loadLibrary() {
        val name = System.mapLibraryName("amethyst")
        // 1) Instalado: o pacote do Compose coloca os recursos do app em compose.application.resources.dir.
        // 2) Desenvolvimento: -Damethyst.native=<pasta> ou desktop/resources/<sistema>/.
        val candidates = listOfNotNull(
            System.getProperty("compose.application.resources.dir")?.let { File(it, name) },
            System.getProperty("amethyst.native")?.let { File(it, name) },
            File("resources/${osFolder()}/$name"),
            File("desktop/resources/${osFolder()}/$name"),
        )
        val lib = candidates.firstOrNull { it.isFile }
        if (lib != null) System.load(lib.absolutePath) else System.loadLibrary("amethyst")
    }

    private fun osFolder(): String {
        val os = System.getProperty("os.name").lowercase()
        return when {
            os.contains("win") -> "windows"
            os.contains("mac") -> "macos"
            else -> "linux"
        }
    }

    /** 0 = falhou, 1 = GB/GBC, 2 = GBA, 3 = SNES, 4 = Master System, 5 = Game Gear. forceModel: 0 automático, 1 GB, 2 GBC, 3 GBA, 4 SNES, 5 SMS, 6 GG. */
    @JvmStatic external fun loadRom(rom: ByteArray, forceModel: Int): Int
    @JvmStatic external fun loadGbaBios(bios: ByteArray?): Boolean
    @JvmStatic external fun reset()

    /** Máscaras com bit 1 = apertado. Direções: 0 Direita, 1 Esquerda, 2 Cima, 3 Baixo. Botões: 0 A, 1 B, 2 Select, 3 Start, 4 R, 5 L. */
    @JvmStatic external fun setInput(dirs: Int, btns: Int)
    @JvmStatic external fun setEmuState(running: Boolean, mute: Boolean, vol: Float, ffMul: Int, slowMo: Boolean, rewindOn: Boolean)
    @JvmStatic external fun setDmgPalette(idx: Int)
    @JvmStatic external fun setLcdColor(on: Boolean)
    @JvmStatic external fun setAudioFilter(mode: Int)
    @JvmStatic external fun setGbaIdleLoop(on: Boolean)
    @JvmStatic external fun setCheats(codes: Array<String>)

    @JvmStatic external fun startAudio(sampleRate: Int, bufferMode: Int): Boolean
    @JvmStatic external fun stopAudio()
    @JvmStatic external fun setAudioPaused(paused: Boolean)
    /** Preenche [out] com [frames] quadros estéreo em PCM 16 bits little-endian. */
    @JvmStatic external fun audioRead(out: ByteArray, frames: Int)

    /** Copia o quadro novo (RGBA8) para [out]. Devolve (largura shl 16) or altura, ou 0 se nada mudou. */
    @JvmStatic external fun copyFrame(out: ByteArray, filterMode: Int): Int
    @JvmStatic external fun consumeFrameDelta(): Int

    @JvmStatic external fun getSramIfDirty(force: Boolean): ByteArray?
    @JvmStatic external fun setSram(sram: ByteArray)
    @JvmStatic external fun getRtcData(): ByteArray?
    @JvmStatic external fun setRtcData(rtc: ByteArray)
    @JvmStatic external fun getCartInfo(): IntArray
    @JvmStatic external fun saveState(): ByteArray?
    @JvmStatic external fun loadState(state: ByteArray): Boolean
    @JvmStatic external fun rewindStep(): Boolean
    @JvmStatic external fun rewindClear()

    /** Controle de Xbox (XInput): (botões shl 4) or direções, ou -1 sem controle. Veja desktop_bridge.cpp. */
    @JvmStatic external fun pollGamepad(): Int
    @JvmStatic external fun shutdown()
}
