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
import java.net.HttpURLConnection
import java.net.URL
import java.net.URLEncoder
import java.nio.ByteBuffer
import java.text.Normalizer
import java.util.UUID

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
    val sramKey: String = ""
)

data class LayoutItem(
    val x: Float = 0f,
    val y: Float = 0f,
    val s: Float = 1f
)

data class AppSettings(
    val op: Float = 0.95f,
    val sc: Float = 1.0f,
    val hap: Boolean = true,
    val pad: Boolean = true,
    val dz: Int = 13,
    val fit: Int = 0,     // 0=Original, 1=Preencher
    val lin: Int = 0,     // 0=Pixelado, 1=Suave
    val fx: Int = 0,      // 0=Nenhum, 1=Scanlines, 2=Grade, 3=Ambos
    val pal: Int = 0,     // 0=Verde, 1=Cinza, 2=Âmbar, 3=Contraste
    val fs: Int = 1,      // 0=Não, 1=Auto, 2=1, 3=2
    val spd: Int = 2,     // 0=2x, 1=3x, 2=4x
    val vol: Float = 1.0f,
    val mute: Boolean = false,
    val aq: Int = 1,      // 0=Econômica, 1=Padrão
    val lat: Int = 1,     // 0=Baixo, 1=Normal, 2=Seguro
    val sysm: Int = 0,    // 0=Auto, 1=DMG, 2=CGB
    val asv: Int = 1,     // 0=Não, 1=15s, 2=Pausa
    val sfps: Boolean = false,
    val lay: Map<String, LayoutItem> = emptyMap()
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

    fun rawHeader(d: ByteArray): String {
        val end = if (d.size > 0x143 && (d[0x143].toInt() and 0x80) != 0) 0x143 else 0x144
        if (d.size < end) return ""
        val sb = StringBuilder()
        for (i in 0x134 until end) {
            val c = d[i].toInt() and 0xFF
            if (c in 0x20..0x7E) sb.append(c.toChar())
        }
        return sb.toString().trim()
    }

    fun origTitle(d: ByteArray, fileName: String): String {
        val raw = rawHeader(d)
        val up = raw.uppercase()
        HD_MAP[up]?.let { return it }
        if (Regex("[A-Za-z]{2}").containsMatchIn(raw)) {
            return raw.replace('_', ' ')
                .split(Regex("\\s+"))
                .filter { it.isNotEmpty() }
                .joinToString(" ") { w ->
                    w.lowercase().replaceFirstChar { it.uppercase() }
                }
        }
        return fileName.replace(Regex("\\.[^.]+$"), "")
    }
}

class AmethystStorage(private val ctx: Context) {
    private val prefs = ctx.getSharedPreferences("amethyst_prefs", Context.MODE_PRIVATE)
    private val romDir = File(ctx.filesDir, "roms").apply { mkdirs() }
    private val sramDir = File(ctx.filesDir, "sram").apply { mkdirs() }
    private val stateDir = File(ctx.filesDir, "states").apply { mkdirs() }
    val coverDir = File(ctx.filesDir, "covers").apply { mkdirs() }
    private val metaFile = File(ctx.filesDir, "library.json")

    private fun safeKey(id: String): String =
        id.replace(Regex("[^a-zA-Z0-9._-]"), "_")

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
                    sramKey = o.optString("sramKey", "")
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
        if (sramKey.isEmpty()) return
        File(sramDir, safeKey(sramKey) + ".sav").writeBytes(data)
    }

    fun loadSram(sramKey: String): ByteArray? {
        if (sramKey.isEmpty()) return null
        val f = File(sramDir, safeKey(sramKey) + ".sav")
        return if (f.exists()) f.readBytes() else null
    }

    fun saveState(sramKey: String, data: ByteArray) {
        if (sramKey.isEmpty()) return
        File(stateDir, safeKey(sramKey) + ".sta").writeBytes(data)
    }

    fun loadState(sramKey: String): ByteArray? {
        if (sramKey.isEmpty()) return null
        val f = File(stateDir, safeKey(sramKey) + ".sta")
        return if (f.exists()) f.readBytes() else null
    }

    fun clearAllStates() {
        stateDir.listFiles()?.forEach { it.delete() }
    }

    fun saveScreenshotCover(id: String, rgba: ByteArray): String? {
        return try {
            val bmp = Bitmap.createBitmap(160, 144, Bitmap.Config.ARGB_8888)
            bmp.copyPixelsFromBuffer(ByteBuffer.wrap(rgba))
            val out = File(coverDir, safeKey(id) + "_snap.png")
            FileOutputStream(out).use { bmp.compress(Bitmap.CompressFormat.PNG, 90, it) }
            bmp.recycle()
            out.absolutePath
        } catch (_: Exception) {
            null
        }
    }

    fun loadSettings(): AppSettings {
        val raw = prefs.getString("settings", null) ?: return AppSettings()
        return try {
            val o = JSONObject(raw)
            val layObj = o.optJSONObject("lay")
            val layMap = mutableMapOf<String, LayoutItem>()
            if (layObj != null) {
                for (k in layObj.keys()) {
                    val it = layObj.getJSONObject(k)
                    layMap[k] = LayoutItem(
                        x = it.optDouble("x", 0.0).toFloat(),
                        y = it.optDouble("y", 0.0).toFloat(),
                        s = it.optDouble("s", 1.0).toFloat()
                    )
                }
            }
            AppSettings(
                op = o.optDouble("op", 0.95).toFloat(),
                sc = o.optDouble("sc", 1.0).toFloat(),
                hap = o.optBoolean("hap", true),
                pad = o.optBoolean("pad", true),
                dz = o.optInt("dz", 13),
                fit = o.optInt("fit", 0),
                lin = o.optInt("lin", 0),
                fx = o.optInt("fx", 0),
                pal = o.optInt("pal", 0),
                fs = o.optInt("fs", 1),
                spd = o.optInt("spd", 2),
                vol = o.optDouble("vol", 1.0).toFloat(),
                mute = o.optBoolean("mute", false),
                aq = o.optInt("aq", 1),
                lat = o.optInt("lat", 1),
                sysm = o.optInt("sysm", 0),
                asv = o.optInt("asv", 1),
                sfps = o.optBoolean("sfps", false),
                lay = layMap
            )
        } catch (_: Exception) {
            AppSettings()
        }
    }

    fun saveSettings(s: AppSettings) {
        val layObj = JSONObject()
        s.lay.forEach { (k, v) ->
            layObj.put(k, JSONObject().apply {
                put("x", v.x.toDouble())
                put("y", v.y.toDouble())
                put("s", v.s.toDouble())
            })
        }
        val o = JSONObject().apply {
            put("op", s.op.toDouble())
            put("sc", s.sc.toDouble())
            put("hap", s.hap)
            put("pad", s.pad)
            put("dz", s.dz)
            put("fit", s.fit)
            put("lin", s.lin)
            put("fx", s.fx)
            put("pal", s.pal)
            put("fs", s.fs)
            put("spd", s.spd)
            put("vol", s.vol.toDouble())
            put("mute", s.mute)
            put("aq", s.aq)
            put("lat", s.lat)
            put("sysm", s.sysm)
            put("asv", s.asv)
            put("sfps", s.sfps)
            put("lay", layObj)
        }
        prefs.edit().putString("settings", o.toString()).apply()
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

    suspend fun scrape(game: GameMeta, storage: AmethystStorage, force: Boolean): GameMeta =
        withContext(Dispatchers.IO) {
            if (game.metaOk && !force) return@withContext game
            val clean = game.title.replace(Regex("\\s*[(\\[][^)\\]]*[)\\]]"), "").trim().ifEmpty { game.title }
            val norm = Normalizer.normalize(clean, Normalizer.Form.NFD).replace(Regex("[\\u0300-\\u036f]"), "")
            val bases = linkedSetOf(clean, norm, if (norm.contains(" - ")) norm else norm.replaceFirst(Regex("^(\\S+)\\s+"), "$1 - "))
            val pl = if (game.sys == "gbc") "Nintendo_-_Game_Boy_Color" else "Nintendo_-_Game_Boy"
            val regs = listOf(" (USA, Europe) (SGB Enhanced)", " (USA, Europe)", " (USA)", " (World)", " (Europe)")
            val cands = mutableListOf<String>()
            if (game.title.contains("(")) cands.add(game.title)
            for (b in bases) for (rg in regs) cands.add(b + rg)

            var coverFilePath = if (force) "" else game.coverPath
            for (c in cands) {
                val san = enc(c.replace(Regex("[&*/:<>?\\\\|\"]"), "_"))
                val png = httpGet("https://raw.githubusercontent.com/libretro-thumbnails/$pl/master/Named_Boxarts/$san.png")
                if (png != null && png.size > 100) {
                    val out = File(storage.coverDir, game.id.replace(Regex("[^a-zA-Z0-9._-]"), "_") + ".png")
                    out.writeBytes(png)
                    coverFilePath = out.absolutePath
                    break
                }
            }

            var desc = if (force) "" else game.desc
            var rating = if (force) "" else game.rating
            var year = if (force) "" else game.year
            var wikiThumbUrl = ""
            val wClean = clean.replace(Regex("\\b(version|edition)\\b", RegexOption.IGNORE_CASE), "").replace(Regex("\\s+"), " ").trim().ifEmpty { clean }
            val skipW = Regex("^(game boy|game boy color|game boy advance|nintendo|super nintendo|pokémon \\(série|pokémon \\(video game series\\))$|\\((character|personagem|anime|manga|mangá|tv|film)\\)", RegexOption.IGNORE_CASE)

            for (lang in listOf("en", "pt")) {
                try {
                    val srRaw = httpGet("https://$lang.wikipedia.org/w/api.php?action=query&list=search&srsearch=${enc("$wClean Game Boy")}&srlimit=5&format=json") ?: continue
                    val hitsArr = JSONObject(String(srRaw)).optJSONObject("query")?.optJSONArray("search") ?: continue
                    var pickedTitle: String? = null
                    val firstWord = wClean.lowercase().split(" ").firstOrNull() ?: ""
                    for (i in 0 until hitsArr.length()) {
                        val t = hitsArr.getJSONObject(i).optString("title")
                        if (!skipW.containsMatchIn(t.trim())) {
                            if (pickedTitle == null || t.lowercase().contains(firstWord)) {
                                pickedTitle = t
                                if (t.lowercase().contains(firstWord)) break
                            }
                        }
                    }
                    val titleHit = pickedTitle ?: continue
                    val smRaw = httpGet("https://$lang.wikipedia.org/api/rest_v1/page/summary/${enc(titleHit)}") ?: continue
                    val sm = JSONObject(String(smRaw))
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
                                val dt = cl?.optJSONArray("P577")?.optJSONObject(0)?.optJSONObject("mainsnak")?.optJSONObject("datavalue")?.optJSONObject("value")?.optString("time", "") ?: ""
                                if (dt.length >= 5) year = dt.substring(1, 5)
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
