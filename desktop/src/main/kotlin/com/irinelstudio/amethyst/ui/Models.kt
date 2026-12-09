// Cópia adaptada de android/app/src/main/java/com/irinelstudio/amethyst/Models.kt para a versão de PC.
// Ao mudar o visual no Android, repita a mudança aqui.
package com.irinelstudio.amethyst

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
    val sys: String, // "gb" or "gbc"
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
    val cheats: List<String> = emptyList(),
    /** Versão de PC: caminho do arquivo da ROM no disco. */
    val path: String = ""
)

data class LayoutItem(
    val x: Float = 0f,
    val y: Float = 0f,
    val s: Float = 1f,
    val a: Float? = null // opacidade por controle; null = usa a opacidade geral
)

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

    /** Título do cabeçalho de GB com as 15 letras (Pokémon Yellow tem marca de GBC e nome longo). */
    fun rawHeaderLong(d: ByteArray): String {
        if (d.size < 0x143) return ""
        val sb = StringBuilder()
        for (i in 0x134 until 0x143) {
            val c = d[i].toInt() and 0xFF
            if (c == 0) break
            if (c in 0x20..0x7E) sb.append(c.toChar())
        }
        return sb.toString().trim()
    }

    /** Nome oficial (o das capas) pelo cabeçalho da ROM, de GB/GBC ou GBA; null se não conhecido. */
    fun officialName(d: ByteArray, fileName: String): String? =
        if (segaSystem(fileName) != null || isSnesRom(d, fileName)) null
        else if (isGbaRom(d, fileName)) gbaOfficialByCode(d)
        else HD_MAP[rawHeaderLong(d).uppercase()] ?: HD_MAP[rawHeader(d).uppercase()]

    /** Tradução para português, pelo nome do arquivo: "(BR)", "PT-BR", "Português", "Traduzido"... */
    fun isPtBr(fileName: String): Boolean =
        Regex("(?i)(\\bpt[-_ ]?br\\b|[(\\[ _-]br[)\\] _.-]|portugu[eê]s|traduzid|tradu[cç][aã]o)").containsMatchIn(fileName)

    /** Acrescenta "(PT-BR)" ao nome oficial das traduções, para não confundir com o jogo original. */
    fun withPtBr(title: String, fileName: String): String =
        if (isPtBr(fileName) && !title.contains("PT-BR", ignoreCase = true)) "$title (PT-BR)" else title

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
            (HD_MAP[rawHeaderLong(d).uppercase()] ?: HD_MAP[up])?.let { return it }
        }
        if (cleanFile.length >= 4 && (!cleanFile.matches(Regex("^[A-Za-z0-9]{1,8}$")) || cleanFile != cleanFile.uppercase())) {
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
            val fileName = File(game.path).name
            val romOfficial = if (romBytes != null) RomHeader.officialName(romBytes, fileName) else null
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
                "gba" -> "Nintendo_-_Game_Boy_Advance"
                "snes" -> "Nintendo_-_Super_Nintendo_Entertainment_System"
                "sms" -> "Sega_-_Master_System_-_Mark_III"
                "gg" -> "Sega_-_Game_Gear"
                "sg" -> "Sega_-_SG-1000"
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
                "gba" -> "Game Boy Advance"
                "snes" -> "Super Nintendo"
                "sms" -> "Sega Master System"
                "gg" -> "Sega Game Gear"
                "sg" -> "Sega SG-1000"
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
                title = RomHeader.withPtBr(effectiveTitle, fileName),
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
