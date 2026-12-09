package com.irinelstudio.amethyst.desktop

import java.io.File
import javax.sound.sampled.AudioFormat
import javax.sound.sampled.AudioSystem
import javax.sound.sampled.SourceDataLine
import kotlin.concurrent.thread

/**
 * Um jogo rodando: carrega a ROM, toca o som, guarda o save (.sav) e os estados salvos.
 * O emulador em si roda numa thread do lado C++ (desktop_bridge.cpp).
 */
class Emulator(private val settings: DesktopSettings) {
    var rom: RomEntry? = null
        private set
    var system = "gb"
        private set

    @Volatile var paused = false
        private set
    @Volatile private var fastForward = false
    @Volatile private var rewinding = false

    private var audioThread: Thread? = null
    @Volatile private var audioQuit = false
    private var lastSramCheck = 0L

    // Teclado e controle somam as máscaras (bit 1 = apertado).
    var keyDirs = 0
    var keyBtns = 0
    var padDirs = 0
    var padBtns = 0

    private fun saveFile(ext: String) = File(AppDirs.saves, "${rom!!.key}.$ext")
    fun stateFile(slot: Int) = File(AppDirs.states, "${rom!!.key}.st$slot")

    /** Abre um jogo. Devolve uma mensagem de erro, ou null se deu certo. */
    fun open(entry: RomEntry): String? {
        close()
        val bytes = RomFiles.readBytes(entry.file) ?: return "Não consegui ler o arquivo ${entry.file.name}."
        val kind = NativeCore.loadRom(bytes, when (entry.system) { "snes" -> 4; "sms" -> if (com.irinelstudio.amethyst.RomHeader.isPalName(entry.file.name)) 7 else 5; "gg" -> 6; "sg" -> 8; else -> 0 })
        if (kind == 0) return "Este arquivo não parece uma ROM de GB, GBC, GBA, Super Nintendo, Master System ou Game Gear."
        rom = entry
        val info = NativeCore.getCartInfo()
        system = when (info.getOrNull(2)) { 8 -> "sg"; 6 -> "gg"; 5 -> "sms"; 4 -> "snes"; 2 -> "gba"; 1 -> "gbc"; else -> "gb" }
        saveFile("sav").takeIf { it.isFile }?.let { NativeCore.setSram(it.readBytes()) }
        saveFile("rtc").takeIf { it.isFile }?.let { NativeCore.setRtcData(it.readBytes()) }
        NativeCore.rewindClear()
        applySettings()
        startAudio()
        paused = false
        syncState()
        return null
    }

    fun applySettings() {
        NativeCore.setLcdColor(settings.lcdColor)
        NativeCore.setDmgPalette(settings.dmgPalette)
        syncState()
    }

    fun syncState() {
        val running = rom != null && !paused
        val ff = if (fastForward) settings.ffSpeed else 1
        NativeCore.setEmuState(running, settings.mute || rewinding, settings.volume, ff, false, settings.rewind)
        NativeCore.setAudioPaused(!running)
    }

    fun pause(p: Boolean) {
        if (rom == null) return
        paused = p
        if (p) flushSave(force = false)
        syncState()
    }

    fun setFastForward(on: Boolean) {
        if (fastForward == on) return
        fastForward = on
        syncState()
    }

    fun setRewinding(on: Boolean) {
        if (rewinding == on) return
        rewinding = on
        syncState()
    }

    /** Chamado a cada quadro da tela: envia os botões e cuida do voltar no tempo e do save automático. */
    fun tick(nowMs: Long, frameCount: Long) {
        if (rom == null) return
        val pad = NativeCore.pollGamepad()
        if (pad >= 0) {
            padDirs = pad and 0x0F
            padBtns = pad shr 4
            // No SNES, os botões Y/X do controle Xbox (de cima e da esquerda) viram X/Y,
            // na mesma posição do controle do Super Nintendo; o turbo fica só no teclado.
            if (system == "snes") {
                var p = padBtns and (TURBO_A or TURBO_B).inv()
                if (padBtns and TURBO_A != 0) p = p or BTN_X
                if (padBtns and TURBO_B != 0) p = p or BTN_Y
                padBtns = p
            }
        } else {
            padDirs = 0
            padBtns = 0
        }
        var btns = (keyBtns or padBtns)
        // Turbo A/B: alterna a cada 2 quadros.
        val turboOn = (frameCount / 2) % 2 == 0L
        if (btns and TURBO_A != 0 && turboOn) btns = btns or BTN_A
        if (btns and TURBO_B != 0 && turboOn) btns = btns or BTN_B
        // Bits 6/7 da ponte nativa são X/Y (só o SNES usa).
        var core = btns and 0x3F
        if (btns and BTN_X != 0) core = core or 64
        if (btns and BTN_Y != 0) core = core or 128
        NativeCore.setInput(keyDirs or padDirs, core)
        setFastForward(btns and FAST != 0)
        val wantRewind = settings.rewind && btns and REWIND != 0 && !paused
        setRewinding(wantRewind)
        if (wantRewind && frameCount % 3 == 0L) NativeCore.rewindStep()
        if (nowMs - lastSramCheck > 2000) {
            lastSramCheck = nowMs
            flushSave(force = false)
        }
    }

    fun reset() {
        if (rom == null) return
        NativeCore.reset()
        NativeCore.rewindClear()
    }

    fun saveState(slot: Int): Boolean {
        if (rom == null) return false
        val st = NativeCore.saveState() ?: return false
        return runCatching { stateFile(slot).writeBytes(st) }.isSuccess
    }

    fun loadState(slot: Int): Boolean {
        if (rom == null) return false
        val f = stateFile(slot)
        if (!f.isFile) return false
        val ok = NativeCore.loadState(f.readBytes())
        if (ok) NativeCore.rewindClear()
        return ok
    }

    fun flushSave(force: Boolean) {
        if (rom == null) return
        NativeCore.getSramIfDirty(force)?.let { data ->
            // Grava num arquivo temporário e troca, para não corromper o save se o PC desligar no meio.
            val f = saveFile("sav")
            val tmp = File(f.parentFile, f.name + ".tmp")
            runCatching {
                tmp.writeBytes(data)
                if (!tmp.renameTo(f)) {
                    f.delete()
                    tmp.renameTo(f)
                }
            }
        }
        NativeCore.getRtcData()?.let { runCatching { saveFile("rtc").writeBytes(it) } }
    }

    fun close() {
        if (rom == null) return
        NativeCore.setEmuState(false, true, 0f, 1, false, false)
        flushSave(force = true)
        stopAudio()
        rom = null
    }

    fun shutdown() {
        close()
        NativeCore.shutdown()
    }

    private fun startAudio() {
        stopAudio()
        val rate = 48000
        val format = AudioFormat(rate.toFloat(), 16, 2, true, false)
        val line: SourceDataLine = runCatching {
            AudioSystem.getSourceDataLine(format).apply { open(format, 2048 * 4) }
        }.getOrNull() ?: return
        if (!NativeCore.startAudio(rate, 1)) {
            line.close()
            return
        }
        audioQuit = false
        audioThread = thread(name = "amethyst-audio", isDaemon = true, priority = Thread.MAX_PRIORITY) {
            val chunk = 256
            val buf = ByteArray(chunk * 4)
            line.start()
            try {
                while (!audioQuit) {
                    NativeCore.audioRead(buf, chunk)
                    line.write(buf, 0, buf.size)
                }
            } finally {
                line.stop()
                line.close()
            }
        }
    }

    private fun stopAudio() {
        audioQuit = true
        audioThread?.join(500)
        audioThread = null
        NativeCore.stopAudio()
    }

    companion object {
        const val DIR_RIGHT = 1
        const val DIR_LEFT = 2
        const val DIR_UP = 4
        const val DIR_DOWN = 8
        const val BTN_A = 1
        const val BTN_B = 2
        const val BTN_SELECT = 4
        const val BTN_START = 8
        const val BTN_R = 16
        const val BTN_L = 32
        const val FAST = 64
        const val REWIND = 128
        const val TURBO_A = 256
        const val TURBO_B = 512
        const val BTN_X = 1024
        const val BTN_Y = 2048
    }
}
