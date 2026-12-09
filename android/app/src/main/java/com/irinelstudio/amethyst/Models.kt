package com.irinelstudio.amethyst

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.io.InputStream
import java.io.OutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.nio.ByteBuffer
import java.security.MessageDigest
import java.text.Normalizer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

data class GameMeta(
    val id: String,
    val title: String,
    val sys: String, // "gb", "gbc", "gba", "snes", "sms" ou "gg"
    val cgb: Boolean,
    val size: Int,
    val date: Long,
    val playedMs: Long = 0L,
    val fav: Boolean = false,
    val desc: String = "",
    val rating: String = "",
    val year: String = "",
    val coverPath: String = "",
    val metaOk: Boolean = false,
    val sramKey: String = "",
    val notes: String = "",
    val cheats: List<String> = emptyList()
)

data class LayoutItem(
    val x: Float = 0f,
    val y: Float = 0f,
    val s: Float = 1f,
    val a: Float? = null // opacidade por controle; null = usa a opacidade geral
)

data class AppSettings(
    val op: Float = 0.95f,
    val sc: Float = 1.0f,
    val hap: Boolean = true,
    val pad: Boolean = true,
    val hideOnPad: Boolean = true,
    val ffHold: Boolean = false,
    val rwBtn: Boolean = false,
    val qslBtn: Boolean = false,
    val recBtn: Boolean = false,       // botão Gravar vídeo ao lado do Turbo
    val recInputOverlay: Int = 1,      // controle no vídeo: 0=Ocultar, 1=Nas laterais pretas
    val dz: Int = 13,
    val fit: Int = 0,     // 0=Original, 1=Preencher
    val bezel: Boolean = false,
    val lin: Int = 0,     // filtro: 0=Pixelado, 1=Suave, 2=Nítido, 3=Scale2x, 4=xBR 2x, 5=xBR 4x
    val fx: Int = 0,      // 0=Nenhum, 1=Scanlines, 2=Grade, 3=Ambos
    val ghost: Float = 0f,
    val bright: Float = 1.0f,
    val contrast: Float = 1.0f,
    val sat: Float = 1.0f,
    val lcdColor: Boolean = false,
    val pal: Int = 0,     // 0..3 presets, 4=Custom
    val customPal: List<Long> = listOf(0xFF9BBC0FL, 0xFF8BAC0FL, 0xFF306230L, 0xFF0F380FL),
    val fs: Int = 1,      // 0=Não, 1=Auto, 2=1, 3=2
    val spd: Int = 2,     // 0=2x, 1=3x, 2=4x
    val slowMo: Boolean = false,
    val batSaver: Boolean = false,
    val resScale: Int = 0, // 0=Auto Mali, 1=100%, 2=75%, 3=50% Batata
    val vol: Float = 1.0f, // up to 1.5f boost
    val mute: Boolean = false,
    val aq: Int = 1,      // 0=Econômica, 1=Padrão
    val audioFilter: Int = 0, // 0=Nítido, 1=Suave, 2=Puro
    val lat: Int = 1,     // 0=Baixo, 1=Normal, 2=Seguro
    val audioFocus: Boolean = true,
    val sysm: Int = 0,    // 0=Auto, 1=DMG, 2=CGB
    val gbaSaveType: Int = 0, // 0=Auto, 1=SRAM, 2=Flash 64K, 3=Flash 128K, 4=EEPROM
    val gbaRtcForce: Boolean = false,
    val asv: Int = 1,     // 0=Não, 1=15s, 2=Pausa
    val autoState: Boolean = false,
    val rewindOn: Boolean = true,
    val sfps: Boolean = false,
    val showClockBat: Boolean = false,
    val showFfBadge: Boolean = true,
    val confirmReset: Boolean = true,
    val quickResumeHub: Boolean = true,
    val btnStyle: Int = 0,          // 0=3D Clássico, 1=Simples
    val swapAB: Boolean = false,
    val autoFireBtn: Boolean = false,
    val themeId: Int = 0,           // índice em AmyTheme.all (UiKit.kt); 0=Ametista
    val linkPip: Boolean = true,
    val linkP2SeparateSav: Boolean = true,
    val fpsLimitMode: Int = 0,      // 0=60 FPS, 1=59.7Hz Real, 2=Ilimitado
    val vsyncMode: Boolean = true,
    val integerScale: Boolean = false,
    val vignette: Boolean = false,
    val sharpness: Float = 0f,
    val colorTemp: Int = 0,         // 0=Neutra, 1=Quente, 2=Fria
    val gammaMode: Int = 0,         // 0=Padrão, 1=GBA Real, 2=Alto Contraste
    val autoPauseBg: Boolean = true,
    val keepScreenOn: Boolean = true,
    val hideNavBar: Boolean = true,
    val confirmExit: Boolean = false,
    val autoLoadLast: Boolean = false,
    val saveToast: Boolean = true,
    val cheatAutoApply: Boolean = true,
    val dpadDiagonal: Boolean = true,
    val hapticStrength: Int = 1,    // 0=Fraca, 1=Média, 2=Forte
    val turboSpeed: Int = 1,        // 0=10Hz, 1=15Hz, 2=25Hz
    val muteInFf: Boolean = false,
    val audioBass: Float = 0f,
    val audioStereoSep: Float = 1f,
    val rewindInterval: Int = 1,    // 0=0.5s, 1=0.75s, 2=1.5s
    val rewindSlots: Int = 1,       // 0=12, 1=24, 2=48
    val gbaBiosSkip: Boolean = true,
    val gbaIdleLoop: Boolean = true,
    val gbColorizeDmg: Boolean = true,
    val screenshotFmt: Int = 0,     // 0=PNG, 1=JPEG
    val showBatteryIcon: Boolean = true,
    val hudCompact: Boolean = false,
    val gridColumns: Int = 0,       // 0=Auto, 1=3, 2=4, 3=5
    val lay: Map<String, LayoutItem> = emptyMap(),
    val layPort: Map<String, LayoutItem> = emptyMap(),
    val keymap: Map<String, Int> = emptyMap()
) {
    fun layoutFor(isLandscape: Boolean): Map<String, LayoutItem> =
        if (isLandscape) lay else layPort.ifEmpty { lay }

    fun withLayout(isLandscape: Boolean, map: Map<String, LayoutItem>): AppSettings =
        if (isLandscape) copy(lay = map) else copy(layPort = map)
}

data class ProfileData(
    val name: String = "Player 1",
    val id: String = "#PP-" + UUID.randomUUID().toString().take(4).uppercase(),
    val av: Int = 0,
    val photoPath: String = ""
)

object RomHeader {
    private val HD_MAP = mapOf(
        "POKEMON RED" to "Pokemon - Red Version",
        "POKEMON BLUE" to "Pokemon - Blue Version",
        "POKEMON YELLOW" to "Pokemon - Yellow Version - Special Pikachu Edition",
        "POKEMON_GLD" to "Pokemon - Gold Version",
        "POKEMON_GOLD" to "Pokemon - Gold Version",
        "POKEMON_SLV" to "Pokemon - Silver Version",
        "POKEMON SILVER" to "Pokemon - Silver Version",
        "PM_CRYSTAL" to "Pokemon - Crystal Version",
        "POKEMON CRYSTAL" to "Pokemon - Crystal Version",
        "POKEPINBALL" to "Pokemon Pinball",
        "POKEMON TCG" to "Pokemon Trading Card Game",
        "ZELDA" to "Legend of Zelda, The - Link's Awakening",
        "AZLJ" to "Legend of Zelda, The - Link's Awakening DX",
        "ZELDA DX" to "Legend of Zelda, The - Link's Awakening DX",
        "ZELDA AGES" to "Legend of Zelda, The - Oracle of Ages",
        "ZELDA SEASONS" to "Legend of Zelda, The - Oracle of Seasons",
        "SUPER MARIOLAND" to "Super Mario Land",
        "MARIOLAND2" to "Super Mario Land 2 - 6 Golden Coins",
        "WARIOLAND" to "Wario Land - Super Mario Land 3",
        "WARIO LAND 2" to "Wario Land II",
        "WARIO LAND 3" to "Wario Land 3",
        "SUPER MARIODX" to "Super Mario Bros. Deluxe",
        "KIRBY DREAM LAND" to "Kirby's Dream Land",
        "KIRBY2" to "Kirby's Dream Land 2",
        "METROID2" to "Metroid II - Return of Samus",
        "DONKEY KONG" to "Donkey Kong",
        "DKLAND" to "Donkey Kong Land",
        "DR.MARIO" to "Dr. Mario",
        "TETRIS" to "Tetris",
        "TETRIS DX" to "Tetris DX"
    )

    // ---- Master System e Game Gear (só pela extensão: o cartucho não tem cabeçalho com título)
    fun isSmsExt(ext: String) = ext.lowercase() == "sms"
    fun isGgExt(ext: String) = ext.lowercase() == "gg"
    fun isSgExt(ext: String) = ext.lowercase() == "sg"   // SG-1000
    fun isSegaExt(ext: String) = isSmsExt(ext) || isGgExt(ext) || isSgExt(ext)
    fun segaSystem(fileName: String): String? {
        val ext = fileName.substringAfterLast('.', "")
        return if (isGgExt(ext)) "gg" else if (isSmsExt(ext)) "sms" else if (isSgExt(ext)) "sg" else null
    }

    /** Master System europeu (50 Hz) pelas etiquetas do nome do arquivo, como "(Europe)", "(PAL)" ou "(E)". */
    private val PAL_TAG = Regex("(?i)\\((?:[^)]*[,\\s])?(europe|pal|australia|france|germany|spain|italy|sweden|netherlands|uk|e)\\b[^)]*\\)")
    private val NTSC_TAG = Regex("(?i)\\b(usa|japan|brazil|world|ntsc|korea)\\b")
    fun isPalName(fileName: String): Boolean = PAL_TAG.containsMatchIn(fileName) && !NTSC_TAG.containsMatchIn(fileName)

    // ---- Super Nintendo
    private val SNES_EXT = setOf("sfc", "smc", "swc", "fig")
    fun isSnesExt(ext: String) = ext.lowercase() in SNES_EXT

    fun isSnesRom(d: ByteArray, fileName: String = ""): Boolean {
        if (isSnesExt(fileName.substringAfterLast('.', ""))) return true
        if (d.size < 0x8000 || isGbaRom(d, fileName)) return false
        val skip = if ((d.size and 0x3FF) == 0x200) 0x200 else 0
        for (base in intArrayOf(0x7FC0, 0xFFC0)) {
            val o = skip + base
            if (o + 0x20 > d.size) continue
            val chk = (d[o + 0x1E].toInt() and 0xFF) or ((d[o + 0x1F].toInt() and 0xFF) shl 8)
            val cmp = (d[o + 0x1C].toInt() and 0xFF) or ((d[o + 0x1D].toInt() and 0xFF) shl 8)
            if (chk != 0 && (chk xor cmp) == 0xFFFF) return true
        }
        return false
    }

    // Título interno do cartucho (21 letras no cabeçalho LoROM ou HiROM)
    fun snesHeaderTitle(d: ByteArray): String {
        val skip = if ((d.size and 0x3FF) == 0x200) 0x200 else 0
        var best = ""
        var bestScore = -1
        for (base in intArrayOf(0x7FC0, 0xFFC0)) {
            val o = skip + base
            if (o + 0x20 > d.size) continue
            val chk = (d[o + 0x1E].toInt() and 0xFF) or ((d[o + 0x1F].toInt() and 0xFF) shl 8)
            val cmp = (d[o + 0x1C].toInt() and 0xFF) or ((d[o + 0x1D].toInt() and 0xFF) shl 8)
            val sb = StringBuilder()
            var printable = 0
            for (i in 0 until 21) {
                val c = d[o + i].toInt() and 0xFF
                if (c in 0x20..0x7E) { sb.append(c.toChar()); printable++ } else sb.append(' ')
            }
            val score = printable + (if ((chk xor cmp) == 0xFFFF) 30 else 0)
            if (score > bestScore) { bestScore = score; best = sb.toString().trim() }
        }
        return best.replace(Regex("\\s+"), " ")
    }

    fun isGbaRom(d: ByteArray, fileName: String = ""): Boolean {
        if (fileName.lowercase().endsWith(".gba")) return true
        return d.size >= 0xC0 && d[0xB2] == 0x96.toByte() && (d[3] == 0xEA.toByte() || d.size > 0x400000)
    }

    fun rawGbaHeader(d: ByteArray): String {
        if (d.size < 0xB0) return ""
        val sb = StringBuilder()
        for (i in 0xA0 until 0xAC) {
            val c = d[i].toInt() and 0xFF
            if (c == 0) break
            if (c in 0x20..0x7E) sb.append(c.toChar())
        }
        for (i in 0xAC until 0xB0) {
            val c = d[i].toInt() and 0xFF
            if (c in 0x20..0x7E) sb.append(c.toChar())
        }
        return sb.toString().trim()
    }

    fun rawHeader(d: ByteArray): String {
        val end = if (d.size > 0x143 && (d[0x143].toInt() and 0x80) != 0) 0x13F else 0x144
        if (d.size < end) return ""
        val sb = StringBuilder()
        for (i in 0x134 until end) {
            val c = d[i].toInt() and 0xFF
            if (c == 0) break
            if (c in 0x20..0x7E) sb.append(c.toChar())
        }
        return sb.toString().trim()
    }

    private val GBA_CODE_MAP = mapOf(
        "BPR" to "Pokemon - FireRed Version",
        "BPG" to "Pokemon - LeafGreen Version",
        "BPE" to "Pokemon - Emerald Version",
        "AXV" to "Pokemon - Ruby Version",
        "AXP" to "Pokemon - Sapphire Version",
        "BKA" to "Pokemon Mystery Dungeon - Red Rescue Team",
        "B24" to "Pokemon - FireRed Version",
        "B96" to "Pokemon - LeafGreen Version",
        "AMK" to "Mario Kart - Super Circuit",
        "BZM" to "Legend of Zelda, The - The Minish Cap",
        "AZL" to "Legend of Zelda, The - A Link to the Past & Four Swords",
        "FMZ" to "Legend of Zelda, The - The Minish Cap",
        "AMZ" to "Metroid - Zero Mission",
        "AMT" to "Metroid Fusion",
        "A2D" to "Super Mario Advance 2 - Super Mario World",
        "AA2" to "Super Mario Advance",
        "AMA" to "Super Mario Advance",
        "A3A" to "Super Mario Advance 3 - Yoshi's Island",
        "AX4" to "Super Mario Advance 4 - Super Mario Bros. 3",
        "A88" to "Mario & Luigi - Superstar Saga",
        "B7K" to "Kirby & The Amazing Mirror",
        "A7K" to "Kirby - Nightmare in Dream Land",
        "AE7" to "Fire Emblem",
        "BE8" to "Fire Emblem - The Sacred Stones",
        "AFJ" to "Fire Emblem - Fuuin no Tsurugi",
        "AGS" to "Golden Sun",
        "AGF" to "Golden Sun - The Lost Age",
        "AWR" to "Advance Wars",
        "AW2" to "Advance Wars 2 - Black Hole Rising",
        "A2C" to "Castlevania - Aria of Sorrow",
        "AAM" to "Castlevania - Aria of Sorrow",
        "ACV" to "Castlevania - Circle of the Moon",
        "ACH" to "Castlevania - Harmony of Dissonance",
        "ASN" to "Sonic Advance",
        "A2N" to "Sonic Advance 2",
        "B3N" to "Sonic Advance 3",
        "A3S" to "Sonic Battle",
        "A2T" to "Final Fantasy Tactics Advance",
        "AFX" to "Final Fantasy Tactics Advance",
        "B4F" to "Final Fantasy IV Advance",
        "BZ5" to "Final Fantasy V Advance",
        "BZ6" to "Final Fantasy VI Advance",
        "BFF" to "Final Fantasy I & II - Dawn of Souls",
        "BDZ" to "Dragon Ball Z - Buu's Fury",
        "ALG" to "Dragon Ball Z - The Legacy of Goku",
        "AL2" to "Dragon Ball Z - The Legacy of Goku II",
        "BDR" to "Dragon Ball - Advanced Adventure",
        "BDB" to "Dragon Ball Z - Supersonic Warriors",
        "ARE" to "Mega Man Battle Network",
        "AE2" to "Mega Man Battle Network 2",
        "A6B" to "Mega Man Battle Network 3 - Blue Version",
        "A3X" to "Mega Man Battle Network 3 - White Version",
        "B4B" to "Mega Man Battle Network 4 - Blue Moon",
        "B4W" to "Mega Man Battle Network 4 - Red Sun",
        "BRB" to "Mega Man Battle Network 5 - Team ProtoMan",
        "BRK" to "Mega Man Battle Network 5 - Team Colonel",
        "BR5" to "Mega Man Battle Network 6 - Cybeast Falzar",
        "BR6" to "Mega Man Battle Network 6 - Cybeast Gregar",
        "ARZ" to "Mega Man Zero",
        "A62" to "Mega Man Zero 2",
        "BZ3" to "Mega Man Zero 3",
        "B4Z" to "Mega Man Zero 4",
        "A3U" to "Mother 3",
        "A87" to "Wario Land 4",
        "AWW" to "WarioWare, Inc. - Mega Microgame$!",
        "RZW" to "WarioWare - Twisted!",
        "A5D" to "Donkey Kong Country",
        "BD2" to "Donkey Kong Country 2",
        "B3D" to "Donkey Kong Country 3",
        "B6D" to "DK - King of Swing",
        "AYN" to "Harvest Moon - Friends of Mineral Town",
        "BFG" to "Harvest Moon - More Friends of Mineral Town",
        "BMG" to "Mario Golf - Advance Tour",
        "BTM" to "Mario Tennis - Power Tour",
        "BMV" to "Mario vs. Donkey Kong",
        "BMK" to "Mario Party Advance",
        "AY9" to "Yu-Gi-Oh! - The Eternal Duelist Soul",
        "BYG" to "Yu-Gi-Oh! GX - Duel Academy",
        "AYW" to "Yu-Gi-Oh! - Worldwide Edition - Stairway to the Destined Duel",
        "A86" to "Sword of Mana",
        "B8C" to "Kingdom Hearts - Chain of Memories",
        "ATO" to "Tactics Ogre - The Knight of Lodis",
        "U3I" to "Boktai - The Sun Is in Your Hand",
        "U32" to "Boktai 2 - Solar Boy Django",
        "B9M" to "Mother 1+2",
        "AST" to "Starfy",
        "BFV" to "F-Zero - GP Legend",
        "AFZ" to "F-Zero - Maximum Velocity",
        "BCR" to "Crash Bandicoot - The Huge Adventure",
        "BC2" to "Crash Bandicoot 2 - N-Tranced",
        "AYS" to "Yoshi Topsy-Turvy",
        "KHP" to "Yoshi Topsy-Turvy"
    )

    fun gbaOfficialByCode(d: ByteArray): String? {
        if (d.size < 0xB0) return null
        val code4 = buildString {
            for (i in 0xAC until 0xB0) {
                val c = d[i].toInt() and 0xFF
                if (c in 0x20..0x7E) append(c.toChar())
            }
        }.uppercase()
        if (code4.length < 3) return null
        return GBA_CODE_MAP[code4.substring(0, 3)]
    }

    fun origTitle(d: ByteArray, fileName: String): String {
        val baseFile = fileName.replace(Regex("\\.[^.]+$"), "")
        val cleanFile = baseFile
            .replace(Regex("^\\d{3,4}\\s*-\\s*"), "")
            .replace(Regex("\\s*[(\\[][^)\\]]*[)\\]]"), "")
            .replace('_', ' ')
            .replace(Regex("\\s+"), " ")
            .trim()
        val lowerFile = cleanFile.lowercase()
        val isRomHack = Regex("\\b(radical|unbound|glazed|kaizo|clover|gaia|renegade|blazed|theta|flora|platinum|dark rising|liquid crystal|prism|brown|coral|polished|orange|redux|hack|randomizer|emerald rogue|inclement|sinking sapphire)\\b").containsMatchIn(lowerFile)
        segaSystem(fileName)?.let { sid -> return cleanFile.ifEmpty { when (sid) { "gg" -> "Game Gear"; "sg" -> "SG-1000"; else -> "Master System" } } }
        if (isSnesRom(d, fileName)) {
            if (cleanFile.length >= 3 && !cleanFile.matches(Regex("^[A-Za-z0-9]{1,8}$"))) return cleanFile
            val raw = snesHeaderTitle(d)
            if (Regex("[A-Za-z]{2}").containsMatchIn(raw)) {
                return raw.split(' ').filter { it.isNotEmpty() }
                    .joinToString(" ") { w -> w.lowercase().replaceFirstChar { it.uppercase() } }
            }
            return cleanFile.ifEmpty { "Super Nintendo" }
        }
        val isGba = isGbaRom(d, fileName)
        if (isGba && d.size >= 0xB0) {
            if (!isRomHack) {
                gbaOfficialByCode(d)?.let { return it }
            }
            if (cleanFile.length >= 4 && !cleanFile.matches(Regex("^[A-Za-z0-9]{1,8}$")) && cleanFile != cleanFile.uppercase()) {
                return cleanFile
            }
            val raw12 = buildString {
                for (i in 0xA0 until 0xAC) {
                    val c = d[i].toInt() and 0xFF
                    if (c == 0) break
                    if (c in 0x20..0x7E) append(c.toChar())
                }
            }.trim()
            if (Regex("[A-Za-z]{2}").containsMatchIn(raw12)) {
                return raw12.replace('_', ' ')
                    .split(Regex("\\s+"))
                    .filter { it.isNotEmpty() }
                    .joinToString(" ") { w ->
                        w.lowercase().replaceFirstChar { it.uppercase() }
                    }
            }
            if (cleanFile.isNotEmpty()) return cleanFile
        }
        val raw = rawHeader(d)
        val up = raw.uppercase()
        if (!isRomHack) {
            HD_MAP[up]?.let { return it }
        }
        if (cleanFile.length >= 4 && !cleanFile.matches(Regex("^[A-Za-z0-9]{1,8}$"))) {
            return cleanFile
        }
        if (Regex("[A-Za-z]{2}").containsMatchIn(raw)) {
            return raw.replace('_', ' ')
                .split(Regex("\\s+"))
                .filter { it.isNotEmpty() }
                .joinToString(" ") { w ->
                    w.lowercase().replaceFirstChar { it.uppercase() }
                }
        }
        return cleanFile.ifEmpty { baseFile }
    }
}

data class LogEntry(
    val time: String,
    val level: String, // "INFO", "WARN", "ERROR"
    val msg: String
)

object AppLog {
    private val entries = mutableListOf<LogEntry>()
    private val fmt = java.text.SimpleDateFormat("HH:mm:ss", java.util.Locale.getDefault())

    @Synchronized
    fun add(level: String, msg: String) {
        if (entries.size >= 150) entries.removeAt(0)
        entries.add(LogEntry(fmt.format(java.util.Date()), level, msg))
    }

    fun info(msg: String) = add("INFO", msg)
    fun warn(msg: String) = add("WARN", msg)
    fun error(msg: String) = add("ERROR", msg)

    @Synchronized
    fun all(): List<LogEntry> = entries.reversed()

    @Synchronized
    fun errorCount(): Int = entries.count { it.level == "ERROR" }

    @Synchronized
    fun clear() = entries.clear()

    @Synchronized
    fun asText(): String = entries.joinToString("\n") { "[${it.time}] [${it.level}] ${it.msg}" }
}

class AmethystStorage(private val ctx: Context) {
    private val prefs = ctx.getSharedPreferences("amethyst_prefs", Context.MODE_PRIVATE)
    private val romDir = File(ctx.filesDir, "roms").apply { mkdirs() }
    private val sramDir = File(ctx.filesDir, "sram").apply { mkdirs() }
    private val stateDir = File(ctx.filesDir, "states").apply { mkdirs() }
    val coverDir = File(ctx.filesDir, "covers").apply { mkdirs() }
    private val backupDir = File(ctx.filesDir, "backups").apply { mkdirs() }
    private val metaFile = File(ctx.filesDir, "library.json")

    private fun atomicWriteBytes(target: File, data: ByteArray, keepBak: Boolean = true) {
        val parent = target.parentFile ?: return
        if (!parent.exists()) parent.mkdirs()
        val tmp = File(parent, target.name + ".tmp")
        FileOutputStream(tmp).use { fos ->
            fos.write(data)
            fos.flush()
            try { fos.fd.sync() } catch (_: Exception) {}
        }
        if (keepBak && target.exists() && target.length() > 0L) {
            val bak = File(parent, target.name + ".bak")
            try {
                target.copyTo(bak, overwrite = true)
            } catch (_: Exception) {}
        }
        if (!tmp.renameTo(target)) {
            tmp.copyTo(target, overwrite = true)
            tmp.delete()
        }
    }

    private fun readBytesSafe(target: File): ByteArray? {
        if (target.exists() && target.length() > 0L) {
            try { return target.readBytes() } catch (_: Exception) {}
        }
        val bak = File(target.parentFile, target.name + ".bak")
        return if (bak.exists() && bak.length() > 0L) {
            try { bak.readBytes() } catch (_: Exception) { null }
        } else null
    }

    private fun sha256Hex(data: ByteArray): String {
        val digest = MessageDigest.getInstance("SHA-256").digest(data)
        return digest.joinToString("") { "%02x".format(it) }
    }

    private fun safeKey(id: String): String =
        id.replace(Regex("[^a-zA-Z0-9._-]"), "_")

    /** Marca curta e estável de uma ROM (8 primeiros dígitos do SHA-256). */
    fun romTag(bytes: ByteArray): String = sha256Hex(bytes).take(8)

    /** Marca da ROM já guardada para esse id, ou null se o arquivo não existe. */
    fun romTagForId(id: String): String? = loadRomBytes(id)?.let { romTag(it) }

    private fun romTagOf(g: GameMeta): String = loadRomBytes(g.id)?.let { romTag(it) } ?: sha256Hex(g.id.toByteArray()).take(8)

    /**
     * Chave de save para uma ROM nova. Continua sendo o título interno (assim um jogo apagado e adicionado
     * de novo reencontra o save antigo), mas se outra ROM diferente da biblioteca já usa essa chave
     * (ex.: um hack com o mesmo título interno do original), a nova ganha uma chave só dela.
     */
    fun sramKeyFor(baseKey: String, bytes: ByteArray, library: List<GameMeta>, selfId: String): String {
        val others = library.filter { it.id != selfId && it.sramKey == baseKey }
        if (others.isEmpty()) return baseKey
        val tag = romTag(bytes)
        if (others.all { romTagOf(it) == tag }) return baseKey // é a mesma ROM com outro nome de arquivo
        return "$baseKey-$tag"
    }

    /**
     * Separa jogos diferentes que já estavam dividindo o mesmo save (hack x original).
     * O jogo adicionado primeiro fica com a chave antiga; cada ROM diferente ganha uma chave própria e uma
     * CÓPIA dos arquivos atuais (save, relógio e estados). Nenhum arquivo é apagado ou sobrescrito.
     * Devolve a lista atualizada e os títulos que ganharam save próprio.
     */
    fun splitSharedSaveKeys(list: List<GameMeta>): Pair<List<GameMeta>, List<String>> {
        val groups = list.filter { it.sramKey.isNotEmpty() }.groupBy { it.sramKey }.filter { it.value.size > 1 }
        if (groups.isEmpty()) return list to emptyList()
        val used = list.map { it.sramKey }.toMutableSet()
        val newKeys = mutableMapOf<String, String>() // id -> nova chave
        // Grupos já conferidos que são a mesma ROM repetida: não precisa ler as ROMs de novo a cada abertura.
        val checked = prefs.getStringSet("sharedKeyChecked", emptySet()) ?: emptySet()
        val nowChecked = mutableSetOf<String>()
        for ((key, members) in groups) {
            val sig = key + "|" + members.map { it.id }.sorted().joinToString("|")
            if (sig in checked) { nowChecked.add(sig); continue }
            val sorted = members.sortedBy { it.date }
            val keyByTag = mutableMapOf<String, String>()
            keyByTag[romTagOf(sorted.first())] = key
            for (g in sorted.drop(1)) {
                val tag = romTagOf(g)
                val nk = keyByTag.getOrPut(tag) {
                    var cand = "$key-$tag"
                    var n = 2
                    while (cand in used) cand = "$key-$tag-${n++}"
                    used.add(cand)
                    copySaveFiles(key, cand)
                    cand
                }
                if (nk != key) newKeys[g.id] = nk
            }
            if (members.none { it.id in newKeys }) nowChecked.add(sig)
        }
        prefs.edit().putStringSet("sharedKeyChecked", nowChecked).apply()
        if (newKeys.isEmpty()) return list to emptyList()
        val updated = list.map { g -> newKeys[g.id]?.let { g.copy(sramKey = it) } ?: g }
        saveGames(updated)
        return updated to list.filter { it.id in newKeys }.map { it.title }
    }

    /** Copia .sav/.rtc/.sav2/.rtc2 (e .bak) e os estados de uma chave para outra, sem sobrescrever nada. */
    private fun copySaveFiles(fromKey: String, toKey: String) {
        val from = safeKey(fromKey)
        val to = safeKey(toKey)
        val pattern = Regex("^" + Regex.escape(from) + "(\\..+|_s\\d+\\..+)$")
        for (dir in listOf(sramDir, stateDir)) {
            dir.listFiles()?.forEach { f ->
                val m = pattern.matchEntire(f.name) ?: return@forEach
                val dest = File(dir, to + m.groupValues[1])
                if (!dest.exists()) {
                    try { f.copyTo(dest) } catch (_: Exception) {}
                }
            }
        }
    }

    fun loadGames(): List<GameMeta> {
        if (!metaFile.exists()) return emptyList()
        return try {
            val arr = JSONArray(metaFile.readText())
            List(arr.length()) { i ->
                val o = arr.getJSONObject(i)
                GameMeta(
                    id = o.getString("id"),
                    title = o.getString("title"),
                    sys = o.optString("sys", "gb"),
                    cgb = o.optBoolean("cgb", false),
                    size = o.optInt("size", 0),
                    date = o.optLong("date", 0L),
                    playedMs = o.optLong("playedMs", 0L),
                    fav = o.optBoolean("fav", false),
                    desc = o.optString("desc", ""),
                    rating = o.optString("rating", ""),
                    year = o.optString("year", ""),
                    coverPath = o.optString("coverPath", ""),
                    metaOk = o.optBoolean("metaOk", false),
                    sramKey = o.optString("sramKey", ""),
                    notes = o.optString("notes", ""),
                    cheats = o.optJSONArray("cheats")?.let { ca ->
                        List(ca.length()) { idx -> ca.optString(idx) }.filter { it.isNotBlank() }
                    } ?: emptyList()
                )
            }
        } catch (_: Exception) {
            emptyList()
        }
    }

    fun saveGames(list: List<GameMeta>) {
        val arr = JSONArray()
        for (g in list) {
            arr.put(JSONObject().apply {
                put("id", g.id)
                put("title", g.title)
                put("sys", g.sys)
                put("cgb", g.cgb)
                put("size", g.size)
                put("date", g.date)
                put("playedMs", g.playedMs)
                put("fav", g.fav)
                put("desc", g.desc)
                put("rating", g.rating)
                put("year", g.year)
                put("coverPath", g.coverPath)
                put("metaOk", g.metaOk)
                put("sramKey", g.sramKey)
                put("notes", g.notes)
                put("cheats", JSONArray(g.cheats))
            })
        }
        metaFile.writeText(arr.toString())
    }

    fun saveRomBytes(id: String, bytes: ByteArray) {
        File(romDir, safeKey(id) + ".bin").writeBytes(bytes)
    }

    fun loadRomBytes(id: String): ByteArray? {
        val f = File(romDir, safeKey(id) + ".bin")
        return if (f.exists()) f.readBytes() else null
    }

    fun deleteGameFiles(g: GameMeta) {
        File(romDir, safeKey(g.id) + ".bin").delete()
        File(stateDir, safeKey(g.sramKey) + ".sta").delete()
        if (g.coverPath.isNotEmpty()) File(g.coverPath).delete()
    }

    fun saveSram(sramKey: String, data: ByteArray) {
        if (sramKey.isEmpty() || data.isEmpty()) return
        atomicWriteBytes(File(sramDir, safeKey(sramKey) + ".sav"), data)
    }

    fun loadSram(sramKey: String): ByteArray? {
        if (sramKey.isEmpty()) return null
        return readBytesSafe(File(sramDir, safeKey(sramKey) + ".sav"))
    }

    fun hasSram(sramKey: String): Boolean =
        sramKey.isNotEmpty() && File(sramDir, safeKey(sramKey) + ".sav").exists()

    fun sramSizeBytes(sramKey: String): Long =
        if (sramKey.isEmpty()) 0L else File(sramDir, safeKey(sramKey) + ".sav").takeIf { it.exists() }?.length() ?: 0L

    fun deleteSram(sramKey: String) {
        if (sramKey.isEmpty()) return
        File(sramDir, safeKey(sramKey) + ".sav").delete()
        File(sramDir, safeKey(sramKey) + ".sav.bak").delete()
        File(sramDir, safeKey(sramKey) + ".rtc").delete()
        File(sramDir, safeKey(sramKey) + ".rtc.bak").delete()
    }

    fun saveSram2(sramKey: String, data: ByteArray) {
        if (sramKey.isEmpty() || data.isEmpty()) return
        atomicWriteBytes(File(sramDir, safeKey(sramKey) + ".sav2"), data)
    }

    fun loadSram2(sramKey: String): ByteArray? {
        if (sramKey.isEmpty()) return null
        return readBytesSafe(File(sramDir, safeKey(sramKey) + ".sav2"))
    }

    fun saveRtc2(sramKey: String, data: ByteArray) {
        if (sramKey.isEmpty() || data.isEmpty()) return
        atomicWriteBytes(File(sramDir, safeKey(sramKey) + ".rtc2"), data)
    }

    fun loadRtc2(sramKey: String): ByteArray? {
        if (sramKey.isEmpty()) return null
        return readBytesSafe(File(sramDir, safeKey(sramKey) + ".rtc2"))
    }

    fun saveRtc(sramKey: String, data: ByteArray) {
        if (sramKey.isEmpty() || data.isEmpty()) return
        atomicWriteBytes(File(sramDir, safeKey(sramKey) + ".rtc"), data)
    }

    fun loadRtc(sramKey: String): ByteArray? {
        if (sramKey.isEmpty()) return null
        return readBytesSafe(File(sramDir, safeKey(sramKey) + ".rtc"))
    }

    private fun stateFile(sramKey: String, slot: Int): File =
        if (slot <= 0) File(stateDir, safeKey(sramKey) + ".sta")
        else File(stateDir, safeKey(sramKey) + "_s$slot.sta")

    fun stateThumbFile(sramKey: String, slot: Int): File =
        File(stateDir, safeKey(sramKey) + "_s$slot.png")

    fun hasState(sramKey: String, slot: Int = 0): Boolean =
        sramKey.isNotEmpty() && stateFile(sramKey, slot).exists()

    fun saveState(sramKey: String, data: ByteArray, slot: Int = 0, rgbaThumb: ByteArray? = null, thumbW: Int = 160, thumbH: Int = 144) {
        if (sramKey.isEmpty() || data.isEmpty()) return
        atomicWriteBytes(stateFile(sramKey, slot), data)
        if (rgbaThumb != null && rgbaThumb.size >= thumbW * thumbH * 4) {
            try {
                val bmp = Bitmap.createBitmap(thumbW, thumbH, Bitmap.Config.ARGB_8888)
                bmp.copyPixelsFromBuffer(ByteBuffer.wrap(rgbaThumb))
                FileOutputStream(stateThumbFile(sramKey, slot)).use { bmp.compress(Bitmap.CompressFormat.PNG, 85, it) }
                bmp.recycle()
            } catch (_: Exception) {
            }
        }
    }

    fun loadState(sramKey: String, slot: Int = 0): ByteArray? {
        if (sramKey.isEmpty()) return null
        return readBytesSafe(stateFile(sramKey, slot))
    }

    fun clearAllStates() {
        stateDir.listFiles()?.forEach { it.delete() }
    }

    fun saveScreenshotCover(id: String, rgba: ByteArray, w: Int = 160, h: Int = 144): String? {
        if (rgba.size < w * h * 4) return null
        return try {
            val bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
            bmp.copyPixelsFromBuffer(ByteBuffer.wrap(rgba))
            val out = File(coverDir, safeKey(id) + "_snap.png")
            FileOutputStream(out).use { bmp.compress(Bitmap.CompressFormat.PNG, 90, it) }
            bmp.recycle()
            out.absolutePath
        } catch (_: Exception) {
            null
        }
    }

    private fun parseLayout(obj: JSONObject?): Map<String, LayoutItem> {
        val map = mutableMapOf<String, LayoutItem>()
        if (obj != null) {
            for (k in obj.keys()) {
                val it = obj.getJSONObject(k)
                map[k] = LayoutItem(
                    x = it.optDouble("x", 0.0).toFloat(),
                    y = it.optDouble("y", 0.0).toFloat(),
                    s = it.optDouble("s", 1.0).toFloat(),
                    a = if (it.has("a")) it.optDouble("a", 1.0).toFloat() else null
                )
            }
        }
        return map
    }

    private fun layoutToJson(map: Map<String, LayoutItem>): JSONObject {
        val obj = JSONObject()
        map.forEach { (k, v) ->
            obj.put(k, JSONObject().apply {
                put("x", v.x.toDouble())
                put("y", v.y.toDouble())
                put("s", v.s.toDouble())
                v.a?.let { put("a", it.toDouble()) }
            })
        }
        return obj
    }

    /**
     * Opções do app inteiro (tema, grade da biblioteca, atalho no hub, confirmar reinício):
     * valem para todos os consoles. O resto fica separado por console (GB, GBC, GBA).
     */
    private fun withAppWide(s: AppSettings): AppSettings {
        val raw = prefs.getString("settings_app", null) ?: return s
        return try {
            val o = JSONObject(raw)
            s.copy(
                themeId = o.optInt("themeId", s.themeId),
                gridColumns = o.optInt("gridColumns", s.gridColumns),
                quickResumeHub = o.optBoolean("quickResumeHub", s.quickResumeHub),
                confirmReset = o.optBoolean("confirmReset", s.confirmReset)
            )
        } catch (_: Exception) { s }
    }

    fun loadSettings(sys: String = ""): AppSettings = withAppWide(loadSettingsRaw(sys))

    private fun loadSettingsRaw(sys: String): AppSettings {
        val raw = (if (sys.isNotEmpty()) prefs.getString("settings_$sys", null) else null)
            ?: prefs.getString("settings", null)
            ?: return AppSettings()
        return try {
            val o = JSONObject(raw)
            val customPal = o.optJSONArray("customPal")?.let { a ->
                List(4) { idx -> a.optLong(idx, AppSettings().customPal[idx]) }
            } ?: AppSettings().customPal
            val keymap = mutableMapOf<String, Int>()
            o.optJSONObject("keymap")?.let { km ->
                for (k in km.keys()) keymap[k] = km.optInt(k, 0)
            }
            AppSettings(
                op = o.optDouble("op", 0.95).toFloat(),
                sc = o.optDouble("sc", 1.0).toFloat(),
                hap = o.optBoolean("hap", true),
                pad = o.optBoolean("pad", true),
                hideOnPad = o.optBoolean("hideOnPad", true),
                ffHold = o.optBoolean("ffHold", false),
                rwBtn = o.optBoolean("rwBtn", false),
                qslBtn = o.optBoolean("qslBtn", false),
                recBtn = o.optBoolean("recBtn", false),
                recInputOverlay = if (o.optInt("recInputOverlay", 1) == 0) 0 else 1,
                dz = o.optInt("dz", 13),
                fit = o.optInt("fit", 0),
                bezel = o.optBoolean("bezel", false),
                lin = o.optInt("lin", 0).coerceIn(0, 5),
                fx = o.optInt("fx", 0),
                ghost = o.optDouble("ghost", 0.0).toFloat(),
                bright = o.optDouble("bright", 1.0).toFloat(),
                contrast = o.optDouble("contrast", 1.0).toFloat(),
                sat = o.optDouble("sat", 1.0).toFloat(),
                lcdColor = o.optBoolean("lcdColor", false),
                pal = o.optInt("pal", 0),
                customPal = customPal,
                fs = o.optInt("fs", 1),
                spd = o.optInt("spd", 2),
                slowMo = o.optBoolean("slowMo", false),
                batSaver = o.optBoolean("batSaver", false),
                resScale = o.optInt("resScale", 0),
                vol = o.optDouble("vol", 1.0).toFloat().coerceIn(0f, 1.5f),
                mute = o.optBoolean("mute", false),
                aq = o.optInt("aq", 1),
                audioFilter = o.optInt("audioFilter", 0),
                lat = o.optInt("lat", 1),
                audioFocus = o.optBoolean("audioFocus", true),
                sysm = o.optInt("sysm", 0),
                gbaSaveType = o.optInt("gbaSaveType", 0),
                gbaRtcForce = o.optBoolean("gbaRtcForce", false),
                asv = o.optInt("asv", 1),
                autoState = o.optBoolean("autoState", false),
                rewindOn = o.optBoolean("rewindOn", true),
                sfps = o.optBoolean("sfps", false),
                showClockBat = o.optBoolean("showClockBat", false),
                showFfBadge = o.optBoolean("showFfBadge", true),
                confirmReset = o.optBoolean("confirmReset", true),
                quickResumeHub = o.optBoolean("quickResumeHub", true),
                btnStyle = o.optInt("btnStyle", 0),
                swapAB = o.optBoolean("swapAB", false),
                autoFireBtn = o.optBoolean("autoFireBtn", false),
                themeId = o.optInt("themeId", 0),
                linkPip = o.optBoolean("linkPip", true),
                linkP2SeparateSav = o.optBoolean("linkP2SeparateSav", true),
                fpsLimitMode = o.optInt("fpsLimitMode", 0),
                vsyncMode = o.optBoolean("vsyncMode", true),
                integerScale = o.optBoolean("integerScale", false),
                vignette = o.optBoolean("vignette", false),
                sharpness = o.optDouble("sharpness", 0.0).toFloat(),
                colorTemp = o.optInt("colorTemp", 0),
                gammaMode = o.optInt("gammaMode", 0),
                autoPauseBg = o.optBoolean("autoPauseBg", true),
                keepScreenOn = o.optBoolean("keepScreenOn", true),
                hideNavBar = o.optBoolean("hideNavBar", true),
                confirmExit = o.optBoolean("confirmExit", false),
                autoLoadLast = o.optBoolean("autoLoadLast", false),
                saveToast = o.optBoolean("saveToast", true),
                cheatAutoApply = o.optBoolean("cheatAutoApply", true),
                dpadDiagonal = o.optBoolean("dpadDiagonal", true),
                hapticStrength = o.optInt("hapticStrength", 1),
                turboSpeed = o.optInt("turboSpeed", 1),
                muteInFf = o.optBoolean("muteInFf", false),
                audioBass = o.optDouble("audioBass", 0.0).toFloat(),
                audioStereoSep = o.optDouble("audioStereoSep", 1.0).toFloat(),
                rewindInterval = o.optInt("rewindInterval", 1),
                rewindSlots = o.optInt("rewindSlots", 1),
                gbaBiosSkip = o.optBoolean("gbaBiosSkip", true),
                gbaIdleLoop = o.optBoolean("gbaIdleLoop", true),
                gbColorizeDmg = o.optBoolean("gbColorizeDmg", true),
                screenshotFmt = o.optInt("screenshotFmt", 0),
                showBatteryIcon = o.optBoolean("showBatteryIcon", true),
                hudCompact = o.optBoolean("hudCompact", false),
                gridColumns = o.optInt("gridColumns", 0),
                lay = parseLayout(o.optJSONObject("lay")),
                layPort = parseLayout(o.optJSONObject("layPort")),
                keymap = keymap
            )
        } catch (_: Exception) {
            AppSettings()
        }
    }

    fun saveSettings(s: AppSettings, sys: String = "") {
        prefs.edit().putString("settings_app", JSONObject().apply {
            put("themeId", s.themeId)
            put("gridColumns", s.gridColumns)
            put("quickResumeHub", s.quickResumeHub)
            put("confirmReset", s.confirmReset)
        }.toString()).apply()
        val kmObj = JSONObject()
        s.keymap.forEach { (k, v) -> kmObj.put(k, v) }
        val cpArr = JSONArray()
        s.customPal.forEach { cpArr.put(it) }
        val o = JSONObject().apply {
            put("op", s.op.toDouble())
            put("sc", s.sc.toDouble())
            put("hap", s.hap)
            put("pad", s.pad)
            put("hideOnPad", s.hideOnPad)
            put("ffHold", s.ffHold)
            put("rwBtn", s.rwBtn)
            put("qslBtn", s.qslBtn)
            put("recBtn", s.recBtn)
            put("recInputOverlay", s.recInputOverlay)
            put("dz", s.dz)
            put("fit", s.fit)
            put("bezel", s.bezel)
            put("lin", s.lin)
            put("fx", s.fx)
            put("ghost", s.ghost.toDouble())
            put("bright", s.bright.toDouble())
            put("contrast", s.contrast.toDouble())
            put("sat", s.sat.toDouble())
            put("lcdColor", s.lcdColor)
            put("pal", s.pal)
            put("customPal", cpArr)
            put("fs", s.fs)
            put("spd", s.spd)
            put("slowMo", s.slowMo)
            put("batSaver", s.batSaver)
            put("resScale", s.resScale)
            put("vol", s.vol.toDouble())
            put("mute", s.mute)
            put("aq", s.aq)
            put("audioFilter", s.audioFilter)
            put("lat", s.lat)
            put("audioFocus", s.audioFocus)
            put("sysm", s.sysm)
            put("gbaSaveType", s.gbaSaveType)
            put("gbaRtcForce", s.gbaRtcForce)
            put("asv", s.asv)
            put("autoState", s.autoState)
            put("rewindOn", s.rewindOn)
            put("sfps", s.sfps)
            put("showClockBat", s.showClockBat)
            put("showFfBadge", s.showFfBadge)
            put("confirmReset", s.confirmReset)
            put("quickResumeHub", s.quickResumeHub)
            put("btnStyle", s.btnStyle)
            put("swapAB", s.swapAB)
            put("autoFireBtn", s.autoFireBtn)
            put("themeId", s.themeId)
            put("linkPip", s.linkPip)
            put("linkP2SeparateSav", s.linkP2SeparateSav)
            put("fpsLimitMode", s.fpsLimitMode)
            put("vsyncMode", s.vsyncMode)
            put("integerScale", s.integerScale)
            put("vignette", s.vignette)
            put("sharpness", s.sharpness.toDouble())
            put("colorTemp", s.colorTemp)
            put("gammaMode", s.gammaMode)
            put("autoPauseBg", s.autoPauseBg)
            put("keepScreenOn", s.keepScreenOn)
            put("hideNavBar", s.hideNavBar)
            put("confirmExit", s.confirmExit)
            put("autoLoadLast", s.autoLoadLast)
            put("saveToast", s.saveToast)
            put("cheatAutoApply", s.cheatAutoApply)
            put("dpadDiagonal", s.dpadDiagonal)
            put("hapticStrength", s.hapticStrength)
            put("turboSpeed", s.turboSpeed)
            put("muteInFf", s.muteInFf)
            put("audioBass", s.audioBass.toDouble())
            put("audioStereoSep", s.audioStereoSep.toDouble())
            put("rewindInterval", s.rewindInterval)
            put("rewindSlots", s.rewindSlots)
            put("gbaBiosSkip", s.gbaBiosSkip)
            put("gbaIdleLoop", s.gbaIdleLoop)
            put("gbColorizeDmg", s.gbColorizeDmg)
            put("screenshotFmt", s.screenshotFmt)
            put("showBatteryIcon", s.showBatteryIcon)
            put("hudCompact", s.hudCompact)
            put("gridColumns", s.gridColumns)
            put("lay", layoutToJson(s.lay))
            put("layPort", layoutToJson(s.layPort))
            put("keymap", kmObj)
        }
        val key = if (sys.isNotEmpty()) "settings_$sys" else "settings"
        prefs.edit().putString(key, o.toString()).apply()
    }

    fun storageSummary(): Triple<Long, Long, Long> {
        val romsBytes = romDir.listFiles()?.sumOf { it.length() } ?: 0L
        val savBytes = sramDir.listFiles()?.sumOf { it.length() } ?: 0L
        val cacheBytes = (stateDir.listFiles()?.sumOf { it.length() } ?: 0L) +
            (coverDir.listFiles()?.sumOf { it.length() } ?: 0L)
        return Triple(romsBytes, savBytes, cacheBytes)
    }

    fun clearCoverCache() {
        coverDir.listFiles()?.forEach {
            if (it.name != "avatar_profile.png") it.delete()
        }
    }

    fun backupStats(): Triple<Int, Int, Long> {
        val savCnt = sramDir.listFiles()?.count { it.isFile && (it.name.endsWith(".sav") || it.name.endsWith(".sav2")) } ?: 0
        val staCnt = stateDir.listFiles()?.count { it.isFile && it.name.endsWith(".sta") } ?: 0
        val lastAt = prefs.getLong("last_backup_at", 0L)
        return Triple(savCnt, staCnt, lastAt)
    }

    fun listLocalSnapshots(): List<File> =
        backupDir.listFiles()?.filter { it.isFile && it.name.endsWith(".zip") }
            ?.sortedByDescending { it.lastModified() } ?: emptyList()

    fun createLocalSafetySnapshot(tag: String = "cofre"): File? {
        return try {
            val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date())
            val out = File(backupDir, "amethyst-${tag}-$stamp.zip")
            val tmp = File(backupDir, out.name + ".tmp")
            FileOutputStream(tmp).use { exportFullBackupZip(it, updateTimestamp = (tag == "cofre")) }
            if (!tmp.renameTo(out)) {
                tmp.copyTo(out, overwrite = true)
                tmp.delete()
            }
            val all = listLocalSnapshots()
            if (all.size > 4) {
                all.drop(4).forEach { it.delete() }
            }
            out
        } catch (_: Exception) {
            null
        }
    }

    fun restoreLocalSnapshot(file: File): Boolean {
        if (!file.exists()) return false
        return try {
            file.inputStream().use { importFullBackupZip(it) }
        } catch (_: Exception) {
            false
        }
    }

    fun exportFullBackupZip(outStream: OutputStream, updateTimestamp: Boolean = true) {
        val hashes = JSONObject()
        ZipOutputStream(outStream).use { zos ->
            val bj = exportFullBackupJson().toByteArray(Charsets.UTF_8)
            hashes.put("backup.json", sha256Hex(bj))
            zos.putNextEntry(ZipEntry("backup.json"))
            zos.write(bj)
            zos.closeEntry()

            sramDir.listFiles()?.forEach { f ->
                if (f.isFile && !f.name.endsWith(".tmp") && !f.name.endsWith(".bak")) {
                    val bytes = f.readBytes()
                    val entryName = "sram/${f.name}"
                    hashes.put(entryName, sha256Hex(bytes))
                    zos.putNextEntry(ZipEntry(entryName))
                    zos.write(bytes)
                    zos.closeEntry()
                }
            }

            stateDir.listFiles()?.forEach { f ->
                if (f.isFile && !f.name.endsWith(".tmp") && !f.name.endsWith(".bak")) {
                    val bytes = f.readBytes()
                    val entryName = "states/${f.name}"
                    hashes.put(entryName, sha256Hex(bytes))
                    zos.putNextEntry(ZipEntry(entryName))
                    zos.write(bytes)
                    zos.closeEntry()
                }
            }

            val avatar = File(coverDir, "avatar_profile.png")
            if (avatar.exists()) {
                val bytes = avatar.readBytes()
                hashes.put("avatar_profile.png", sha256Hex(bytes))
                zos.putNextEntry(ZipEntry("avatar_profile.png"))
                zos.write(bytes)
                zos.closeEntry()
            }

            val manifest = JSONObject().apply {
                put("version", 2)
                put("createdAt", System.currentTimeMillis())
                put("fileCount", hashes.length())
                put("sha256", hashes)
            }.toString(2).toByteArray(Charsets.UTF_8)
            zos.putNextEntry(ZipEntry("manifest.json"))
            zos.write(manifest)
            zos.closeEntry()
        }
        if (updateTimestamp) {
            prefs.edit().putLong("last_backup_at", System.currentTimeMillis()).apply()
        }
    }

    fun importFullBackupZip(inStream: InputStream): Boolean {
        return try {
            val entries = linkedMapOf<String, ByteArray>()
            ZipInputStream(inStream).use { zis ->
                var entry = zis.nextEntry
                while (entry != null) {
                    if (!entry.isDirectory) {
                        entries[entry.name] = zis.readBytes()
                    }
                    zis.closeEntry()
                    entry = zis.nextEntry
                }
            }
            if (entries.isEmpty()) return false

            // Verify SHA-256 checksums if manifest.json is present
            entries["manifest.json"]?.let { mBytes ->
                val manifest = JSONObject(mBytes.toString(Charsets.UTF_8))
                val shaObj = manifest.optJSONObject("sha256") ?: return false
                for (k in shaObj.keys()) {
                    val data = entries[k] ?: return false
                    if (!sha256Hex(data).equals(shaObj.optString(k), ignoreCase = true)) {
                        return false
                    }
                }
            }

            // Create safety snapshot before overwriting existing saves
            createLocalSafetySnapshot("pre-import")

            var ok = false
            for ((name, bytes) in entries) {
                when {
                    name == "backup.json" -> {
                        ok = importFullBackupJson(bytes.toString(Charsets.UTF_8)) || ok
                    }
                    name.startsWith("sram/") -> {
                        val safeName = File(name).name
                        if (safeName.isNotEmpty() && !safeName.endsWith(".tmp")) {
                            atomicWriteBytes(File(sramDir, safeName), bytes)
                            ok = true
                        }
                    }
                    name.startsWith("states/") -> {
                        val safeName = File(name).name
                        if (safeName.isNotEmpty() && !safeName.endsWith(".tmp")) {
                            atomicWriteBytes(File(stateDir, safeName), bytes)
                            ok = true
                        }
                    }
                    name == "avatar_profile.png" -> {
                        atomicWriteBytes(File(coverDir, "avatar_profile.png"), bytes, keepBak = false)
                        ok = true
                    }
                }
            }
            ok
        } catch (_: Exception) {
            false
        }
    }

    fun exportFullBackupJson(): String {
        val root = JSONObject()
        root.put("amethystBackup", 1)
        root.put("settings", JSONObject(prefs.getString("settings", "{}") ?: "{}"))
        for (sys in listOf("gb", "gbc", "gba", "snes", "sms", "gg", "sg")) {
            prefs.getString("settings_$sys", null)?.let { raw ->
                root.put("settings_$sys", JSONObject(raw))
            }
        }
        prefs.getString("settings_app", null)?.let { root.put("settings_app", JSONObject(it)) }
        root.put("profile", JSONObject(prefs.getString("profile", "{}") ?: "{}"))
        if (metaFile.exists()) root.put("library", JSONArray(metaFile.readText()))
        return root.toString(2)
    }

    fun importFullBackupJson(raw: String): Boolean {
        return try {
            val root = JSONObject(raw)
            if (!root.has("amethystBackup")) return false
            root.optJSONObject("settings")?.let { prefs.edit().putString("settings", it.toString()).apply() }
            for (sys in listOf("gb", "gbc", "gba", "snes", "sms", "gg", "sg")) {
                root.optJSONObject("settings_$sys")?.let { prefs.edit().putString("settings_$sys", it.toString()).apply() }
            }
            root.optJSONObject("settings_app")?.let { prefs.edit().putString("settings_app", it.toString()).apply() }
            root.optJSONObject("profile")?.let { prefs.edit().putString("profile", it.toString()).apply() }
            root.optJSONArray("library")?.let { lib ->
                val existingById = loadGames().associateBy { it.id }
                val merged = mutableListOf<GameMeta>()
                for (i in 0 until lib.length()) {
                    val o = lib.getJSONObject(i)
                    val id = o.optString("id")
                    val cur = existingById[id]
                    if (cur != null) {
                        merged.add(
                            cur.copy(
                                fav = o.optBoolean("fav", cur.fav),
                                playedMs = maxOf(cur.playedMs, o.optLong("playedMs", 0L)),
                                notes = o.optString("notes", cur.notes),
                                cheats = o.optJSONArray("cheats")?.let { ca ->
                                    List(ca.length()) { idx -> ca.optString(idx) }.filter { it.isNotBlank() }
                                } ?: cur.cheats
                            )
                        )
                    }
                }
                existingById.values.filter { ex -> merged.none { it.id == ex.id } }.forEach { merged.add(it) }
                saveGames(merged)
            }
            true
        } catch (_: Exception) {
            false
        }
    }

    fun loadProfile(): ProfileData {
        val raw = prefs.getString("profile", null)
        if (raw == null) {
            val p = ProfileData()
            saveProfile(p)
            return p
        }
        return try {
            val o = JSONObject(raw)
            ProfileData(
                name = o.optString("name", "Player 1"),
                id = o.optString("id", "#PP-1989"),
                av = o.optInt("av", 0),
                photoPath = o.optString("photoPath", "")
            )
        } catch (_: Exception) {
            ProfileData()
        }
    }

    fun saveProfile(p: ProfileData) {
        val o = JSONObject().apply {
            put("name", p.name)
            put("id", p.id)
            put("av", p.av)
            put("photoPath", p.photoPath)
        }
        prefs.edit().putString("profile", o.toString()).apply()
    }
}

object MetadataScraper {
    private fun httpGet(urlStr: String): ByteArray? {
        var conn: HttpURLConnection? = null
        return try {
            conn = (URL(urlStr).openConnection() as HttpURLConnection).apply {
                connectTimeout = 6000
                readTimeout = 8000
                setRequestProperty("User-Agent", "AmethystEmulator/2.0")
            }
            if (conn.responseCode == 200) conn.inputStream.readBytes() else null
        } catch (_: Exception) {
            null
        } finally {
            conn?.disconnect()
        }
    }

    private fun enc(s: String): String = URLEncoder.encode(s, "UTF-8").replace("+", "%20")

    /**
     * Nomes exatos (com região/revisão) das capas de jogos de Game Boy famosos no acervo da libretro,
     * para os casos em que as combinações de região abaixo não acertam. "gb"/"gbc" = pasta onde a capa está.
     */
    private val GB_EXACT_COVER = mapOf(
        "Pokemon - Yellow Version - Special Pikachu Edition" to ("gb" to "Pokemon - Yellow Version - Special Pikachu Edition (USA, Europe) (CGB+SGB Enhanced)"),
        "Pokemon Pinball" to ("gbc" to "Pokemon Pinball (USA, Australia) (Rumble Version) (SGB Enhanced) (GB Compatible)"),
        "Legend of Zelda, The - Link's Awakening DX" to ("gbc" to "Legend of Zelda, The - Link's Awakening DX (USA, Europe) (Rev 2) (SGB Enhanced) (GB Compatible)"),
        "Donkey Kong" to ("gb" to "Donkey Kong (World) (Rev 1) (SGB Enhanced)"),
        "Pokemon - Crystal Version" to ("gbc" to "Pokemon - Crystal Version (USA, Europe) (Rev 1)")
    )

    /** Regiões mais comuns nos nomes das capas de GB/GBC (jogos de GBC costumam ter "(GB Compatible)"). */
    private val GB_REGIONS = listOf(
        " (USA, Europe) (SGB Enhanced)",
        " (USA, Europe)",
        " (USA)",
        " (World)",
        " (Europe)",
        " (USA) (SGB Enhanced)",
        " (USA, Europe) (SGB Enhanced) (GB Compatible)",
        " (USA, Europe) (GB Compatible)",
        " (USA, Australia) (SGB Enhanced) (GB Compatible)",
        " (USA) (SGB Enhanced) (GB Compatible)",
        " (World) (SGB Enhanced) (GB Compatible)",
        " (USA) (GB Compatible)",
        " (USA, Europe) (CGB+SGB Enhanced)",
        " (USA, Australia)",
        " (World) (Rev 1)",
        " (World) (En,Ja)",
        " (USA, Europe) (Rev 1)",
        " (Japan)"
    )

    private fun fold(s: String): String =
        Normalizer.normalize(s, Normalizer.Form.NFD).replace(Regex("[\\u0300-\\u036f]"), "").lowercase()

    /** Resumo que fala de um personagem (ex.: "Red é o personagem fictício..."), não do jogo. */
    fun looksLikeCharacter(extract: String): Boolean {
        if (extract.isBlank()) return false
        val first = extract.substringBefore(". ")
        val character = Regex("\\b(personagem|character|protagonist|fictional|fict[ií]cio)", RegexOption.IGNORE_CASE)
        val game = Regex("\\b(jogos? eletr[oô]nicos?|video games?|jogos? de (rpg|v[ií]deo|a[cç][aã]o))\\b", RegexOption.IGNORE_CASE)
        return character.containsMatchIn(first) && !game.containsMatchIn(first)
    }

    suspend fun scrape(game: GameMeta, storage: AmethystStorage, force: Boolean): GameMeta =
        withContext(Dispatchers.IO) {
            val badDesc = looksLikeCharacter(game.desc)
            if (game.metaOk && !force && !badDesc) return@withContext game
            val romBytes = storage.loadRomBytes(game.id)
            val romOfficial = if (romBytes != null && game.sys == "gba") RomHeader.gbaOfficialByCode(romBytes) else null
            val effectiveTitle = if (romOfficial != null && (game.title.length <= 14 || game.title.contains("PT-BR", ignoreCase = true) || game.title.equals("PK FR", ignoreCase = true))) romOfficial else game.title
            val clean = effectiveTitle
                .replace(Regex("^\\d{3,4}\\s*-\\s*"), "")
                .replace(Regex("\\s*[(\\[][^)\\]]*[)\\]]"), "")
                .trim()
                .ifEmpty { effectiveTitle }
            val norm = Normalizer.normalize(clean, Normalizer.Form.NFD).replace(Regex("[\\u0300-\\u036f]"), "")
            val bases = linkedSetOf(clean, norm, if (norm.contains(" - ")) norm else norm.replaceFirst(Regex("^(\\S+)\\s+"), "$1 - "))
            if (romOfficial != null) bases.add(romOfficial)
            if (norm.startsWith("The ", ignoreCase = true)) {
                val rest = norm.substring(4)
                bases.add(rest.replaceFirst(" - ", ", The - ").let { if (it.contains(", The")) it else "$rest, The" })
            }
            if (norm.contains("Pokemon", ignoreCase = true) && !norm.contains("Version", ignoreCase = true)) {
                val fixed = norm
                    .replace(Regex("(?i)Fire\\s+Red"), "FireRed")
                    .replace(Regex("(?i)Leaf\\s+Green"), "LeafGreen")
                bases.add("$fixed Version")
                bases.add(fixed.replaceFirst(Regex("(?i)^Pokemon\\s+"), "Pokemon - ") + " Version")
            }
            val pl = when (game.sys) {
                "snes" -> "Nintendo_-_Super_Nintendo_Entertainment_System"
                "sms" -> "Sega_-_Master_System_-_Mark_III"
                "gg" -> "Sega_-_Game_Gear"
                "sg" -> "Sega_-_SG-1000"
                "gba" -> "Nintendo_-_Game_Boy_Advance"
                "gbc" -> "Nintendo_-_Game_Boy_Color"
                else -> "Nintendo_-_Game_Boy"
            }
            val regs = if (game.sys == "gba" || game.sys == "snes" || game.sys == "sms" || game.sys == "gg" || game.sys == "sg") {
                listOf(
                    " (USA)",
                    " (USA, Europe)",
                    " (USA) (Rev 1)",
                    " (USA, Australia)",
                    " (Europe) (En,Fr,De,Es,It)",
                    " (Europe) (En,Ja,Fr,De,Es,It)",
                    " (Europe)",
                    " (World)",
                    " (Japan)"
                )
            } else {
                GB_REGIONS
            }
            // Cada candidato é (pasta da plataforma, nome do arquivo).
            val cands = mutableListOf<Pair<String, String>>()
            if (game.sys == "gb" || game.sys == "gbc") {
                val exact = GB_EXACT_COVER[clean] ?: GB_EXACT_COVER[norm]
                if (exact != null) {
                    cands.add((if (exact.first == "gbc") "Nintendo_-_Game_Boy_Color" else "Nintendo_-_Game_Boy") to exact.second)
                }
            }
            if (effectiveTitle.contains("(")) cands.add(pl to effectiveTitle)
            for (b in bases) for (rg in regs) cands.add(pl to b + rg)
            // Jogos de GB que funcionam no GBC (e vice-versa) às vezes têm a capa guardada na outra pasta.
            val otherPl = when (game.sys) {
                "gbc" -> "Nintendo_-_Game_Boy"
                "gb" -> "Nintendo_-_Game_Boy_Color"
                else -> null
            }

            var coverFilePath = if (force) "" else game.coverPath
            for (folder in listOf("Named_Boxarts", "Named_Titles", "Named_Snaps")) {
                if (coverFilePath.isNotEmpty()) break
                val tries = if (folder == "Named_Boxarts" && otherPl != null) {
                    cands + bases.flatMap { b -> regs.map { rg -> otherPl to b + rg } }
                } else cands
                for ((plat, c) in tries) {
                    val san = enc(c.replace(Regex("[&*/:<>?\\\\|\"]"), "_"))
                    val png = httpGet("https://raw.githubusercontent.com/libretro-thumbnails/$plat/master/$folder/$san.png")
                    if (png != null && png.size > 100) {
                        val out = File(storage.coverDir, game.id.replace(Regex("[^a-zA-Z0-9._-]"), "_") + ".png")
                        out.writeBytes(png)
                        coverFilePath = out.absolutePath
                        break
                    }
                }
            }

            var desc = if (force || badDesc) "" else game.desc
            var rating = if (force) "" else game.rating
            var year = if (force) "" else game.year
            var wikiThumbUrl = ""
            val wClean = clean.replace(Regex("\\b(version|edition)\\b", RegexOption.IGNORE_CASE), "").replace(Regex("\\s+"), " ").trim().ifEmpty { clean }
            val skipW = Regex("^(game boy|game boy color|game boy advance|nintendo|super nintendo|pokémon \\(série|pokémon \\(video game series\\))$|\\((character|personagem|anime|manga|mangá|tv|film)\\)", RegexOption.IGNORE_CASE)

            val wikiSys = when (game.sys) {
                "snes" -> "Super Nintendo"
                "sms" -> "Sega Master System"
                "gg" -> "Sega Game Gear"
                "sg" -> "Sega SG-1000"
                "gba" -> "Game Boy Advance"
                "gbc" -> "Game Boy Color"
                else -> "Game Boy"
            }
            for (lang in listOf("en", "pt")) {
                try {
                    val srRaw = httpGet("https://$lang.wikipedia.org/w/api.php?action=query&list=search&srsearch=${enc("$wClean $wikiSys")}&srlimit=5&format=json") ?: continue
                    val hitsArr = JSONObject(String(srRaw)).optJSONObject("query")?.optJSONArray("search") ?: continue
                    // Ordena os resultados pelas palavras do título que eles contêm (sem acento),
                    // e fica com o primeiro cujo resumo fala de um jogo e não de um personagem.
                    val tokens = fold(wClean).split(Regex("[^a-z0-9]+")).filter { it.length >= 3 }
                    val ranked = (0 until hitsArr.length())
                        .map { hitsArr.getJSONObject(it).optString("title") }
                        .filter { it.isNotBlank() && !skipW.containsMatchIn(it.trim()) }
                        // Só aceita artigos cujo título tenha pelo menos uma palavra do nome do jogo;
                        // antes um jogo desconhecido podia receber a descrição e a capa de outro jogo qualquer.
                        .filter { t -> tokens.isEmpty() || tokens.any { fold(t).contains(it) } }
                        .withIndex()
                        .sortedWith(compareByDescending<IndexedValue<String>> { iv -> tokens.count { fold(iv.value).contains(it) } }.thenBy { it.index })
                        .map { it.value }
                    val isGame = Regex("\\b(game|jogo|nintendo|pokémon|pokemon|rpg|platform|console|handheld|developed|desenvolvido|published|publicado|video game)\\b", RegexOption.IGNORE_CASE)
                    var titleHit: String? = null
                    var sm: JSONObject? = null
                    for (t in ranked.take(3)) {
                        val raw = httpGet("https://$lang.wikipedia.org/api/rest_v1/page/summary/${enc(t)}") ?: continue
                        val obj = JSONObject(String(raw))
                        val e = obj.optString("extract", "")
                        if (!isGame.containsMatchIn("$t $e") || looksLikeCharacter(e)) continue
                        titleHit = t
                        sm = obj
                        break
                    }
                    if (titleHit == null || sm == null) continue
                    val ex = sm.optString("extract", "")
                    if (ex.isNotEmpty() && (lang == "pt" || desc.isEmpty())) desc = ex
                    if ((lang == "en" || wikiThumbUrl.isEmpty())) {
                        val th = sm.optJSONObject("thumbnail")?.optString("source", "") ?: ""
                        if (th.isNotEmpty()) wikiThumbUrl = th
                    }
                    val qid = sm.optString("wikibase_item", "")
                    if (qid.isNotEmpty() && (rating.isEmpty() || year.isEmpty())) {
                        val wdRaw = httpGet("https://www.wikidata.org/w/api.php?action=wbgetentities&ids=$qid&props=claims&format=json")
                        if (wdRaw != null) {
                            val cl = JSONObject(String(wdRaw)).optJSONObject("entities")?.optJSONObject(qid)?.optJSONObject("claims")
                            if (year.isEmpty()) {
                                // Vários lançamentos (Japão, EUA, Europa): fica com o ano mais antigo
                                val dates = cl?.optJSONArray("P577")
                                var minYear = Int.MAX_VALUE
                                if (dates != null) {
                                    for (k in 0 until dates.length()) {
                                        val dt = dates.optJSONObject(k)?.optJSONObject("mainsnak")?.optJSONObject("datavalue")?.optJSONObject("value")?.optString("time", "") ?: ""
                                        val y = if (dt.length >= 5) dt.substring(1, 5).toIntOrNull() else null
                                        if (y != null && y in 1970..2100 && y < minYear) minYear = y
                                    }
                                }
                                if (minYear != Int.MAX_VALUE) year = minYear.toString()
                            }
                            if (rating.isEmpty()) {
                                val rv = cl?.optJSONArray("P444")?.optJSONObject(0)?.optJSONObject("mainsnak")?.optJSONObject("datavalue")?.optString("value", "") ?: ""
                                val m = Regex("([\\d.]+)\\s*(?:/\\s*(\\d+)|%)?").find(rv)
                                if (m != null) {
                                    var v = m.groupValues[1].toFloatOrNull() ?: 0f
                                    val denom = m.groupValues[2].toFloatOrNull()
                                    if (denom != null && denom > 0f) v = v / denom * 10f
                                    else if (rv.contains("%") || v > 10f) v /= 10f
                                    if (v > 0f && v <= 10f) rating = String.format("%.1f", v)
                                }
                            }
                        }
                    }
                } catch (_: Exception) {}
            }

            if (coverFilePath.isEmpty() && wikiThumbUrl.isNotEmpty()) {
                val imgBytes = httpGet(wikiThumbUrl)
                if (imgBytes != null && imgBytes.size > 100) {
                    val out = File(storage.coverDir, game.id.replace(Regex("[^a-zA-Z0-9._-]"), "_") + ".png")
                    out.writeBytes(imgBytes)
                    coverFilePath = out.absolutePath
                }
            }

            game.copy(
                title = effectiveTitle,
                coverPath = coverFilePath,
                desc = desc,
                rating = rating,
                year = year,
                metaOk = true
            )
        }
}

fun formatPlaytime(ms: Long): String {
    val m = ms / 60000L
    return when {
        ms <= 0L -> "Ainda não"
        m < 1L -> "< 1 min"
        m < 60L -> "$m min"
        else -> "${m / 60} h ${m % 60} min"
    }
}

// Tamanho da tela de cada console (pixels da imagem do núcleo)
object Systems {
    fun screenW(sys: String?): Int = when (sys) { "gba" -> 240; "snes", "sms", "sg" -> 256; else -> 160 }
    fun screenH(sys: String?): Int = when (sys) { "gba" -> 160; "snes" -> 224; "sms", "sg" -> 192; else -> 144 }
}
