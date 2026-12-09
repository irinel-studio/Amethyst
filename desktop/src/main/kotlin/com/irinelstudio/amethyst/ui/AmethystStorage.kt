package com.irinelstudio.amethyst

import com.irinelstudio.amethyst.desktop.AppDirs
import com.irinelstudio.amethyst.desktop.RomFiles
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.security.MessageDigest
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

/**
 * Versão de PC do AmethystStorage do Android. A diferença principal: no PC a ROM continua
 * no lugar onde o jogador deixou (GameMeta.path); só os dados do app ficam em %APPDATA%\Amethyst.
 */
class AmethystStorage {
    val coverDir: File = File(AppDirs.root, "covers").apply { mkdirs() }
    private val sramDir: File get() = AppDirs.saves
    private val stateDir: File get() = AppDirs.states
    private val snapDir: File = File(AppDirs.root, "cofre").apply { mkdirs() }
    private val metaFile = File(AppDirs.root, "library.json")
    private val profileFile = File(AppDirs.root, "profile.json")
    private val lastBackupFile = File(AppDirs.root, "last-backup.txt")

    private fun safeKey(id: String): String = id.replace(Regex("[^a-zA-Z0-9._ -]"), "_")

    fun idForPath(path: String): String =
        MessageDigest.getInstance("SHA-256").digest(File(path).absolutePath.lowercase().toByteArray())
            .joinToString("") { "%02x".format(it) }.take(16)

    /** Chave do save: o nome do arquivo da ROM (Pokemon Red.gb -> Pokemon Red.sav), como em outros emuladores de PC. */
    fun sramKeyForPath(path: String): String = File(path).nameWithoutExtension

    fun loadRomBytes(id: String): ByteArray? {
        val g = loadGames().firstOrNull { it.id == id } ?: return null
        return RomFiles.readBytes(File(g.path))
    }

    fun hasSram(sramKey: String): Boolean = sramKey.isNotEmpty() && File(sramDir, safeKey(sramKey) + ".sav").exists()

    fun sramSizeBytes(sramKey: String): Long =
        if (sramKey.isEmpty()) 0L else File(sramDir, safeKey(sramKey) + ".sav").let { if (it.exists()) it.length() else 0L }

    fun deleteSram(sramKey: String) {
        if (sramKey.isEmpty()) return
        File(sramDir, safeKey(sramKey) + ".sav").delete()
        File(sramDir, safeKey(sramKey) + ".rtc").delete()
    }

    // ---------------------------------------------------------------- Biblioteca

    @Synchronized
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
                    } ?: emptyList(),
                    path = o.optString("path", "")
                )
            }
        } catch (_: Exception) {
            emptyList()
        }
    }

    @Synchronized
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
                put("path", g.path)
            })
        }
        val tmp = File(metaFile.parentFile, metaFile.name + ".tmp")
        tmp.writeText(arr.toString())
        if (!tmp.renameTo(metaFile)) {
            tmp.copyTo(metaFile, overwrite = true)
            tmp.delete()
        }
    }

    /** Cria a ficha de um jogo novo a partir do arquivo (título pelo cabeçalho, como no Android). */
    /** Impressão digital do conteúdo da ROM (tamanho + CRC32), para achar o mesmo jogo em outra pasta. */
    fun contentKey(file: File): String? {
        val bytes = RomFiles.readBytes(file) ?: return null
        val crc = java.util.zip.CRC32().apply { update(bytes) }.value
        return "${bytes.size}:$crc"
    }

    fun describeNew(file: File): GameMeta? {
        val bytes = RomFiles.readBytes(file) ?: return null
        if (bytes.size < 0x150) return null
        val innerName = if (file.extension.equals("zip", true)) runCatching {
            java.util.zip.ZipFile(file).use { z -> z.entries().asSequence().firstOrNull { !it.isDirectory && (RomHeader.isSnesExt(it.name.substringAfterLast('.', "")) || RomHeader.isSegaExt(it.name.substringAfterLast('.', ""))) }?.name }
        }.getOrNull() else null
        val sega = RomHeader.segaSystem(innerName ?: file.name)
        val isSnes = sega == null && RomHeader.isSnesRom(bytes, innerName ?: file.name)
        val isGba = sega == null && !isSnes && RomHeader.isGbaRom(bytes, file.name)
        val cgb = sega == null && !isGba && !isSnes && ((bytes[0x143].toInt() and 0xFF) == 0x80 || (bytes[0x143].toInt() and 0xFF) == 0xC0)
        val title = RomHeader.withPtBr(RomHeader.origTitle(bytes, innerName ?: file.name), file.name)
        return GameMeta(
            id = idForPath(file.absolutePath),
            title = title,
            sys = sega ?: if (isSnes) "snes" else if (isGba) "gba" else if (cgb) "gbc" else "gb",
            cgb = cgb,
            size = bytes.size,
            date = 0L,
            sramKey = sramKeyForPath(file.absolutePath),
            path = file.absolutePath
        )
    }

    // ---------------------------------------------------------------- Perfil

    fun loadProfile(): ProfileData {
        if (!profileFile.exists()) return ProfileData().also { saveProfile(it) }
        return try {
            val o = JSONObject(profileFile.readText())
            ProfileData(
                name = o.optString("name", "Player 1"),
                id = o.optString("id", ProfileData().id),
                av = o.optInt("av", 0),
                photoPath = o.optString("photoPath", "")
            )
        } catch (_: Exception) {
            ProfileData()
        }
    }

    fun saveProfile(p: ProfileData) {
        profileFile.writeText(JSONObject().apply {
            put("name", p.name)
            put("id", p.id)
            put("av", p.av)
            put("photoPath", p.photoPath)
        }.toString())
    }

    /** Copia a foto escolhida para a pasta do app (o arquivo original pode sumir depois). */
    fun importPhoto(src: File): String? = runCatching {
        val out = File(AppDirs.root, "foto-perfil." + src.extension.lowercase().ifBlank { "png" })
        src.copyTo(out, overwrite = true)
        out.absolutePath
    }.getOrNull()

    // ---------------------------------------------------------------- Cofre de saves

    /** (quantidade de .sav, quantidade de estados, data do último backup externo) */
    fun backupStats(): Triple<Int, Int, Long> {
        val sav = sramDir.listFiles { f -> f.extension == "sav" }?.size ?: 0
        val sta = stateDir.listFiles { f -> f.extension.startsWith("st") }?.size ?: 0
        val last = lastBackupFile.takeIf { it.exists() }?.readText()?.trim()?.toLongOrNull() ?: 0L
        return Triple(sav, sta, last)
    }

    fun listLocalSnapshots(): List<File> =
        snapDir.listFiles { f -> f.extension == "zip" }?.sortedByDescending { it.lastModified() } ?: emptyList()

    private fun zipSaves(out: File) {
        ZipOutputStream(out.outputStream().buffered()).use { zip ->
            for ((folder, dir) in listOf("saves" to sramDir, "states" to stateDir)) {
                dir.listFiles()?.filter { it.isFile && !it.name.endsWith(".tmp") }?.forEach { f ->
                    zip.putNextEntry(ZipEntry("$folder/${f.name}"))
                    f.inputStream().use { it.copyTo(zip) }
                    zip.closeEntry()
                }
            }
            if (metaFile.exists()) {
                zip.putNextEntry(ZipEntry("library.json"))
                metaFile.inputStream().use { it.copyTo(zip) }
                zip.closeEntry()
            }
        }
    }

    fun createLocalSafetySnapshot(tag: String): File? = runCatching {
        val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(Date())
        val out = File(snapDir, "$tag-$stamp.zip")
        zipSaves(out)
        // Guarda só as 10 cópias mais novas.
        listLocalSnapshots().drop(10).forEach { it.delete() }
        out
    }.getOrNull()

    fun restoreLocalSnapshot(zipFile: File): Boolean = restoreZip(zipFile)

    fun exportBackup(dest: File): Boolean = runCatching {
        zipSaves(dest)
        lastBackupFile.writeText(System.currentTimeMillis().toString())
    }.isSuccess

    fun restoreZip(zipFile: File): Boolean = runCatching {
        // Antes de sobrescrever, guarda uma cópia do que existe agora.
        createLocalSafetySnapshot("antes-de-restaurar")
        ZipInputStream(zipFile.inputStream().buffered()).use { zip ->
            while (true) {
                val e = zip.nextEntry ?: break
                val name = e.name.replace('\\', '/')
                val target = when {
                    name.startsWith("saves/") -> File(sramDir, File(name).name)
                    name.startsWith("states/") -> File(stateDir, File(name).name)
                    else -> null
                }
                if (target != null && !e.isDirectory) target.outputStream().use { zip.copyTo(it) }
            }
        }
        true
    }.getOrDefault(false)
}
