package com.irinelstudio.amethyst.desktop

import java.io.File
import java.util.Properties
import java.util.zip.ZipFile

/** Pastas do app. No Windows: %APPDATA%\Amethyst. */
object AppDirs {
    val root: File by lazy {
        val appData = System.getenv("APPDATA")
        val dir = if (!appData.isNullOrBlank()) File(appData, "Amethyst") else File(System.getProperty("user.home"), ".amethyst")
        dir.apply { mkdirs() }
    }
    val saves: File get() = File(root, "saves").apply { mkdirs() }
    val states: File get() = File(root, "states").apply { mkdirs() }
    val settingsFile: File get() = File(root, "config.properties")
}

/** Configurações do app, gravadas em config.properties. */
class DesktopSettings {
    var filter = 0               // 0 Pixelado, 1 Suave, 2 Nítido, 3 Scale2x, 4 xBR 2x, 5 xBR 4x
    var volume = 1f
    var mute = false
    var lcdColor = false
    var integerScale = false
    var ffSpeed = 3
    var rewind = true
    var pauseOnFocusLoss = true
    var showFps = false
    /** Versão das regras de nome dos jogos; quando sobe, os nomes da biblioteca são refeitos uma vez. */
    var namesVersion = 0
    var dmgPalette = 0
    var romFolder = ""
    var recent = mutableListOf<String>()
    /** Tecla de cada ação (código de tecla do Compose). Veja [Bindings]. */
    val keys: MutableMap<String, Long> = Bindings.defaults().toMutableMap()
    var windowW = 1100
    var windowH = 760

    fun addRecent(path: String) {
        recent.remove(path)
        recent.add(0, path)
        while (recent.size > 30) recent.removeAt(recent.lastIndex)
    }

    fun save() {
        val p = Properties()
        p["filter"] = filter.toString()
        p["volume"] = volume.toString()
        p["mute"] = mute.toString()
        p["lcdColor"] = lcdColor.toString()
        p["integerScale"] = integerScale.toString()
        p["ffSpeed"] = ffSpeed.toString()
        p["rewind"] = rewind.toString()
        p["pauseOnFocusLoss"] = pauseOnFocusLoss.toString()
        p["showFps"] = showFps.toString()
        p["namesVersion"] = namesVersion.toString()
        p["dmgPalette"] = dmgPalette.toString()
        p["romFolder"] = romFolder
        p["recent"] = recent.joinToString("\n")
        p["windowW"] = windowW.toString()
        p["windowH"] = windowH.toString()
        keys.forEach { (action, code) -> p["key.$action"] = code.toString() }
        runCatching { AppDirs.settingsFile.outputStream().use { p.store(it, "Amethyst") } }
    }

    companion object {
        fun load(): DesktopSettings {
            val s = DesktopSettings()
            val f = AppDirs.settingsFile
            if (!f.isFile) return s
            val p = Properties()
            runCatching { f.inputStream().use { p.load(it) } }
            fun str(k: String) = p.getProperty(k)
            s.filter = str("filter")?.toIntOrNull()?.coerceIn(0, 5) ?: s.filter
            s.volume = str("volume")?.toFloatOrNull()?.coerceIn(0f, 1f) ?: s.volume
            s.mute = str("mute")?.toBoolean() ?: s.mute
            s.lcdColor = str("lcdColor")?.toBoolean() ?: s.lcdColor
            s.integerScale = str("integerScale")?.toBoolean() ?: s.integerScale
            s.ffSpeed = str("ffSpeed")?.toIntOrNull()?.coerceIn(2, 10) ?: s.ffSpeed
            s.rewind = str("rewind")?.toBoolean() ?: s.rewind
            s.pauseOnFocusLoss = str("pauseOnFocusLoss")?.toBoolean() ?: s.pauseOnFocusLoss
            s.showFps = str("showFps")?.toBoolean() ?: s.showFps
            s.namesVersion = str("namesVersion")?.toIntOrNull() ?: 0
            s.dmgPalette = str("dmgPalette")?.toIntOrNull()?.coerceIn(0, 4) ?: 0
            s.romFolder = str("romFolder") ?: ""
            s.recent = str("recent")?.split("\n")?.filter { it.isNotBlank() }?.toMutableList() ?: mutableListOf()
            s.windowW = str("windowW")?.toIntOrNull()?.coerceIn(480, 8000) ?: s.windowW
            s.windowH = str("windowH")?.toIntOrNull()?.coerceIn(360, 8000) ?: s.windowH
            Bindings.actions.forEach { a -> str("key.${a.id}")?.toLongOrNull()?.let { s.keys[a.id] = it } }
            return s
        }
    }
}

/** Um jogo encontrado no disco. */
data class RomEntry(val file: File, val title: String, val system: String) {
    val key: String get() = file.nameWithoutExtension
}

object RomFiles {
    val extensions = setOf("gb", "gbc", "gba", "sfc", "smc", "swc", "fig", "sms", "gg", "sg", "zip")

    fun isRom(f: File) = f.isFile && f.extension.lowercase() in extensions

    /** Lê a ROM do disco. Em .zip, pega o primeiro .gb/.gbc/.gba/.sfc/.smc/.sms/.gg dentro. */
    fun readBytes(f: File): ByteArray? = runCatching {
        if (f.extension.equals("zip", true)) {
            ZipFile(f).use { zip ->
                val entry = zip.entries().asSequence().firstOrNull {
                    !it.isDirectory && it.name.substringAfterLast('.').lowercase() in setOf("gb", "gbc", "gba", "sfc", "smc", "swc", "fig", "sms", "gg", "sg")
                } ?: return null
                zip.getInputStream(entry).use { it.readBytes() }
            }
        } else {
            f.readBytes()
        }
    }.getOrNull()

    /** Nome e sistema a partir do cabeçalho (só os primeiros bytes; .zip usa a extensão interna). */
    fun describe(f: File): RomEntry {
        val ext = f.extension.lowercase()
        val innerExt = if (ext == "zip") runCatching {
            ZipFile(f).use { zip ->
                zip.entries().asSequence().firstOrNull { !it.isDirectory && it.name.substringAfterLast('.').lowercase() in setOf("gb", "gbc", "gba", "sfc", "smc", "swc", "fig", "sms", "gg", "sg") }
                    ?.name?.substringAfterLast('.')?.lowercase()
            }
        }.getOrNull() else null
        val head = runCatching {
            if (ext == "zip") null else f.inputStream().use { s -> ByteArray(0x150).also { s.read(it) } }
        }.getOrNull()
        var system = when (innerExt ?: ext) { "gba" -> "gba"; "gbc" -> "gbc"; "sfc", "smc", "swc", "fig" -> "snes"; "sms" -> "sms"; "gg" -> "gg"; "sg" -> "sg"; else -> "gb" }
        var title = ""
        if (system == "snes" || system == "sms" || system == "gg" || system == "sg") {
            // Título vem do nome do arquivo (SNES: o cabeçalho fica no meio da ROM; Sega: não tem título).
        } else if (head != null) {
            if (system == "gba" || (head.size >= 0xC0 && (head[0xB2].toInt() and 0xFF) == 0x96)) {
                system = "gba"
                title = String(head, 0xA0, 12, Charsets.US_ASCII)
            } else if (head.size >= 0x144) {
                val cgb = head[0x143].toInt() and 0xFF
                if (cgb == 0x80 || cgb == 0xC0) system = "gbc"
                title = String(head, 0x134, if (cgb == 0x80 || cgb == 0xC0) 11 else 16, Charsets.US_ASCII)
            }
        }
        title = title.filter { it in ' '..'~' }.trim()
        val pretty = f.nameWithoutExtension.replace(Regex("\\s*[\\[(].*?[\\])]"), "").replace('_', ' ').trim()
        return RomEntry(f, pretty.ifBlank { title.ifBlank { f.nameWithoutExtension } }, system)
    }

    fun scanFolder(dir: File): List<RomEntry> {
        if (!dir.isDirectory) return emptyList()
        return dir.walkTopDown().maxDepth(3).filter { isRom(it) }.map { describe(it) }.sortedBy { it.title.lowercase() }.toList()
    }
}
