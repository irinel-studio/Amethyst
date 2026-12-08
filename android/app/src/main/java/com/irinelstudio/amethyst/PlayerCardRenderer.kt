package com.irinelstudio.amethyst

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RadialGradient
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.toArgb

/**
 * Desenha a imagem PNG do Cartão do Jogador, igual ao cartão da tela (PlayerCardFace):
 * mesmas cores do tema, gema do logo, chip dourado, avatar/foto e barra de XP.
 * O desenho usa um cartão de 400 x 252 "unidades" (como dp) escalado para a largura pedida,
 * então fica nítido em qualquer tamanho. Usa fontes do sistema (Roboto e monoespaçada).
 */
object PlayerCardRenderer {
    private const val CW = 400f
    private const val CH = 252.2f // proporção 1,586 (cartão de banco)

    private fun col(argb: Long): Int = Color(argb).t().toArgb()
    private fun fixed(argb: Long): Int = Color(argb).toArgb()

    private val black: Typeface = Typeface.create("sans-serif-black", Typeface.NORMAL)
    private val bold: Typeface = Typeface.create("sans-serif", Typeface.BOLD)
    private val mono: Typeface = Typeface.create(Typeface.MONOSPACE, Typeface.BOLD)

    private fun txt(color: Int, size: Float, face: Typeface, spacingEm: Float = 0f) = Paint(Paint.ANTI_ALIAS_FLAG or Paint.SUBPIXEL_TEXT_FLAG).apply {
        this.color = color; textSize = size; typeface = face; letterSpacing = spacingEm
    }

    /** Regras das insígnias, iguais às da tela de perfil. */
    private fun unlockedBadges(games: List<GameMeta>): Int {
        val mins = games.sumOf { it.playedMs } / 60000L
        return listOf(
            games.isNotEmpty(), games.size >= 5, mins >= 30, mins >= 120,
            games.any { it.sys == "gbc" }, games.any { it.fav }
        ).count { it }
    }

    private fun fit(p: Paint, text: String, maxW: Float, minSize: Float = 9f): String {
        while (p.measureText(text) > maxW && p.textSize > minSize) p.textSize -= 0.5f
        if (p.measureText(text) <= maxW) return text
        var s = text
        while (s.length > 1 && p.measureText("$s…") > maxW) s = s.dropLast(1)
        return "$s…"
    }

    fun render(profile: ProfileData, games: List<GameMeta>, totMs: Long, level: Int, rank: String, fav: GameMeta?, widthPx: Int = 1600): Bitmap {
        val heightPx = (widthPx * CH / CW).toInt()
        val bmp = Bitmap.createBitmap(widthPx, heightPx, Bitmap.Config.ARGB_8888)
        val c = Canvas(bmp)
        c.scale(widthPx / CW, widthPx / CW)

        val card = RectF(0f, 0f, CW, CH)
        val radius = 20f
        val clip = Path().apply { addRoundRect(card, radius, radius, Path.Direction.CW) }
        c.save()
        c.clipPath(clip)

        // Fundo em degradê diagonal roxo escuro
        val bg = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            shader = LinearGradient(0f, 0f, CW, CH, intArrayOf(col(0xFF2D1756), col(0xFF170C2E), col(0xFF0C0618)), floatArrayOf(0f, 0.5f, 1f), Shader.TileMode.CLAMP)
        }
        c.drawRect(card, bg)

        // Guilhoché: anéis finos saindo do canto superior direito
        val ring = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = 0.6f; color = (col(0xFFC6A9FF) and 0x00FFFFFF) or (0x1C shl 24) }
        for (i in 1..16) c.drawCircle(CW * 1.02f, -CH * 0.08f, CH * 0.12f * i, ring)
        // Facetas de gema grandes no fundo
        val facets = Path().apply {
            moveTo(CW * 0.62f, CH * 1.05f); lineTo(CW * 0.78f, CH * 0.42f); lineTo(CW * 1.05f, CH * 0.55f)
            moveTo(CW * 0.78f, CH * 0.42f); lineTo(CW * 0.96f, CH * 1.05f)
        }
        ring.strokeWidth = 0.8f
        ring.color = (col(0xFFC6A9FF) and 0x00FFFFFF) or (0x26 shl 24)
        c.drawPath(facets, ring)

        // Brilho holográfico parado numa posição bonita
        val sheen = Paint().apply {
            shader = LinearGradient(
                CW * 0.12f, 0f, CW * 0.62f, CH,
                intArrayOf(0x00000000, (col(0xFFC6A9FF) and 0x00FFFFFF) or (0x22 shl 24), 0x28FFE6A3, 0x1A7EE8FA, 0x00000000),
                null, Shader.TileMode.CLAMP
            )
        }
        c.drawRect(card, sheen)

        // ===== Topo: gema, marca e ID =====
        drawGem(c, 16f, 14f, 22f)
        c.drawText("AMETHYST", 44f, 27f, txt(fixed(0xFFFFE6A3), 11f, black, 0.27f))
        c.drawText("CARTÃO DO JOGADOR", 44f, 38f, txt(col(0xFFA99DC6), 7.2f, mono, 0.15f))
        val idLabel = txt(fixed(0xFF6C6187), 7.2f, mono, 0.15f).apply { textAlign = Paint.Align.RIGHT }
        c.drawText("ID", CW - 16f, 23f, idLabel)
        val idP = txt(fixed(0xFFF4EFFF), 11f, mono).apply { textAlign = Paint.Align.RIGHT }
        c.drawText(fit(idP, profile.id, 120f), CW - 16f, 36f, idP)

        // ===== Meio: avatar, nome, nível e XP =====
        val ax = 16f; val ay = 62f; val asz = 76f
        drawAvatar(c, profile, ax, ay, asz)

        val tx = ax + asz + 14f
        val chipW = 34f
        val textR = CW - 16f - chipW - 14f
        val nameP = txt(fixed(0xFFF4EFFF), 19f, black)
        val name = fit(nameP, profile.name.ifBlank { "Player 1" }, textR - tx)
        c.drawText(name, tx, ay + 17f, nameP)
        val line = Paint().apply { color = 0x33FFFFFF; strokeWidth = 0.6f }
        c.drawLine(tx, ay + 21f, textR, ay + 21f, line)

        // Selo de nível + rank
        val lvP = txt(fixed(0xFF1A1030), 11f, mono)
        val lvText = "LV $level"
        val lvW = lvP.measureText(lvText) + 14f
        val lvRect = RectF(tx, ay + 29f, tx + lvW, ay + 45f)
        val lvBg = Paint(Paint.ANTI_ALIAS_FLAG).apply { shader = LinearGradient(lvRect.left, 0f, lvRect.right, 0f, fixed(0xFFFFE6A3), fixed(0xFFE8C36A), Shader.TileMode.CLAMP) }
        c.drawRoundRect(lvRect, 6f, 6f, lvBg)
        c.drawText(lvText, lvRect.left + 7f, lvRect.bottom - 4.2f, lvP)
        val rankP = txt(fixed(0xFFFFE6A3), 10f, bold, 0.12f)
        c.drawText(fit(rankP, rank.uppercase(), textR - lvRect.right - 7f), lvRect.right + 7f, lvRect.bottom - 4f, rankP)

        // Barra de XP
        val mins = totMs / 60000L
        val xp = ((mins % 10) / 10f).coerceIn(0.08f, 1f)
        val barTop = ay + 53f
        val track = RectF(tx, barTop, textR, barTop + 5f)
        c.drawRoundRect(track, 3f, 3f, Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0x22FFFFFF })
        val fill = RectF(tx, barTop, tx + (textR - tx) * xp, barTop + 5f)
        c.drawRoundRect(fill, 3f, 3f, Paint(Paint.ANTI_ALIAS_FLAG).apply {
            shader = LinearGradient(fill.left, 0f, textR, 0f, intArrayOf(col(0xFF9B6CFF), col(0xFFC6A9FF), fixed(0xFFFFE6A3)), null, Shader.TileMode.CLAMP)
        })
        c.drawText("${(xp * 100).toInt()}% para o LV ${(level + 1).coerceAtMost(99)}", tx, barTop + 16f, txt(col(0xFFA99DC6), 9f, mono))

        drawChip(c, CW - 16f - chipW, ay + asz / 2f - 13f, chipW, 26f)

        // ===== Jogo mais jogado =====
        val favY = 178f
        val sep = Paint().apply { color = 0x1AFFFFFF; strokeWidth = 0.6f }
        c.drawLine(16f, favY, CW - 16f, favY, sep)
        c.drawText("MAIS JOGADO", 16f, favY + 13f, txt(fixed(0xFFE8C36A), 7.2f, mono, 0.15f))
        val favTitle = txt(fixed(0xFFF4EFFF), 11f, bold)
        val favName = fav?.title ?: "Jogue uma ROM para definir"
        val rightP = txt(col(0xFFA99DC6), 9f, mono).apply { textAlign = Paint.Align.RIGHT }
        val favInfo = if (fav != null) "${Amy.sysShort(fav.sys)} · ${formatPlaytime(fav.playedMs)}" else ""
        val infoW = if (favInfo.isEmpty()) 0f else rightP.measureText(favInfo) + 10f
        c.drawText(fit(favTitle, favName, CW - 32f - infoW), 16f, favY + 27f, favTitle)
        if (favInfo.isNotEmpty()) c.drawText(favInfo, CW - 16f, favY + 27f, rightP)

        // ===== Base: estatísticas =====
        val sy = CH - 24f
        val vP = txt(fixed(0xFFF4EFFF), 15f, mono)
        val lP = txt(col(0xFFA99DC6), 7.2f, mono, 0.15f)
        fun stat(value: String, label: String, x: Float, align: Paint.Align) {
            vP.textAlign = align; lP.textAlign = align
            c.drawText(value, x, sy, vP)
            c.drawText(label.uppercase(), x, sy + 10f, lP)
        }
        stat("${games.size}", "Jogos", 16f, Paint.Align.LEFT)
        stat(formatPlaytime(totMs), "Tempo", CW / 2f, Paint.Align.CENTER)
        stat("${unlockedBadges(games)}/6", "Insígnias", CW - 16f, Paint.Align.RIGHT)

        c.restore()

        // Borda dourada
        val border = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE; strokeWidth = 1.5f
            shader = LinearGradient(0f, 0f, CW, CH, intArrayOf(fixed(0xFFFFE6A3), fixed(0xFF9C7631), fixed(0xFFE8C36A), fixed(0xFF9C7631), fixed(0xFFFFE6A3)), null, Shader.TileMode.CLAMP)
        }
        c.drawRoundRect(RectF(0.75f, 0.75f, CW - 0.75f, CH - 0.75f), radius, radius, border)
        return bmp
    }

    // ---- Gema do logo (mesmos pontos de ic_launcher_foreground) ----
    private val gem: List<Pair<Long, FloatArray>> = listOf(
        0xFFB48CFFL to floatArrayOf(30.0f, 44.0f, 43.4f, 30.0f, 49.2f, 44.0f),
        0xFFE6D6FFL to floatArrayOf(43.4f, 30.0f, 64.6f, 30.0f, 58.8f, 44.0f, 49.2f, 44.0f),
        0xFF9466F2L to floatArrayOf(64.6f, 30.0f, 78.0f, 44.0f, 58.8f, 44.0f),
        0xFF7442DBL to floatArrayOf(30.0f, 44.0f, 49.2f, 44.0f, 54.0f, 80.0f),
        0xFF5A2BBEL to floatArrayOf(49.2f, 44.0f, 58.8f, 44.0f, 54.0f, 80.0f),
        0xFF3E1890L to floatArrayOf(58.8f, 44.0f, 78.0f, 44.0f, 54.0f, 80.0f)
    )

    private fun drawGem(c: Canvas, x: Float, y: Float, size: Float) {
        // A gema ocupa x 30..78 e y 28..82 no ícone; centraliza esse recorte no quadrado pedido.
        val sc = minOf(size / 50f, size / 54f)
        val ox = x + size / 2f - 54f * sc
        val oy = y + size / 2f - 55f * sc
        val p = Paint(Paint.ANTI_ALIAS_FLAG)
        for ((argb, pts) in gem) {
            val path = Path()
            path.moveTo(ox + pts[0] * sc, oy + pts[1] * sc)
            var i = 2
            while (i < pts.size) { path.lineTo(ox + pts[i] * sc, oy + pts[i + 1] * sc); i += 2 }
            path.close()
            p.color = col(argb)
            c.drawPath(path, p)
        }
    }

    private fun drawChip(c: Canvas, x: Float, y: Float, w: Float, h: Float) {
        val r = RectF(x, y, x + w, y + h)
        val p = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            shader = LinearGradient(x, y, x + w, y + h, intArrayOf(fixed(0xFFFFE6A3), fixed(0xFFE8C36A), fixed(0xFF9C7631)), null, Shader.TileMode.CLAMP)
        }
        c.drawRoundRect(r, h * 0.22f, h * 0.22f, p)
        val l = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0x66704C14; strokeWidth = 0.7f; style = Paint.Style.STROKE }
        c.drawLine(x, y + h * 0.36f, x + w * 0.34f, y + h * 0.36f, l)
        c.drawLine(x, y + h * 0.64f, x + w * 0.34f, y + h * 0.64f, l)
        c.drawLine(x + w * 0.66f, y + h * 0.36f, x + w, y + h * 0.36f, l)
        c.drawLine(x + w * 0.66f, y + h * 0.64f, x + w, y + h * 0.64f, l)
        c.drawRoundRect(RectF(x + w * 0.34f, y + h * 0.2f, x + w * 0.66f, y + h * 0.8f), h * 0.1f, h * 0.1f, l)
    }

    private fun drawAvatar(c: Canvas, profile: ProfileData, x: Float, y: Float, size: Float) {
        val r = RectF(x, y, x + size, y + size)
        val corner = 18f
        val photo = if (profile.photoPath.isNotEmpty()) runCatching { BitmapFactory.decodeFile(profile.photoPath) }.getOrNull() else null
        c.save()
        c.clipPath(Path().apply { addRoundRect(r, corner, corner, Path.Direction.CW) })
        c.drawRect(r, Paint(Paint.ANTI_ALIAS_FLAG).apply {
            shader = RadialGradient(x + size / 2f, y + size / 2f, size * 0.7f, col(0xFF3A2470), col(0xFF120A22), Shader.TileMode.CLAMP)
        })
        if (photo != null) {
            val side = minOf(photo.width, photo.height)
            val src = android.graphics.Rect((photo.width - side) / 2, (photo.height - side) / 2, (photo.width + side) / 2, (photo.height + side) / 2)
            c.drawBitmap(photo, src, r, Paint(Paint.FILTER_BITMAP_FLAG or Paint.ANTI_ALIAS_FLAG))
            photo.recycle()
        } else {
            val inner = size * 0.74f
            drawPixelAvatar(c, profile.av, x + (size - inner) / 2f, y + (size - inner) / 2f, inner)
        }
        c.restore()
        val b = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            style = Paint.Style.STROKE; strokeWidth = 2f
            shader = LinearGradient(x, y, x + size, y + size, intArrayOf(fixed(0xFFFFE6A3), col(0xFF9B6CFF), fixed(0xFF9C7631)), null, Shader.TileMode.CLAMP)
        }
        c.drawRoundRect(RectF(x + 1f, y + 1f, x + size - 1f, y + size - 1f), corner, corner, b)
    }

    /** Mesmos avatares de pixel art da tela (PixelAvatarCanvas), numa grade de 16 x 16. */
    private fun drawPixelAvatar(c: Canvas, idx: Int, x: Float, y: Float, size: Float) {
        val u = size / 16f
        val p = Paint()
        fun px(gx: Int, gy: Int, w: Int, h: Int, argb: Long, themed: Boolean = false) {
            p.color = if (themed) col(argb) else fixed(argb)
            c.drawRect(x + gx * u, y + gy * u, x + (gx + w) * u, y + (gy + h) * u, p)
        }
        when (idx % 4) {
            0 -> {
                px(0, 0, 16, 16, 0xFF2D1F4D, true)
                px(4, 2, 8, 3, 0xFFFF5A76); px(3, 5, 10, 2, 0xFFFFFFFF)
                px(4, 7, 8, 5, 0xFFFFD6A5)
                px(5, 8, 2, 2, 0xFF1A1230, true); px(9, 8, 2, 2, 0xFF1A1230, true)
                px(4, 12, 8, 4, 0xFF38B6FF)
            }
            1 -> {
                px(0, 0, 16, 16, 0xFF162238)
                px(3, 3, 10, 8, 0xFF8F9BB3)
                px(4, 5, 8, 3, 0xFF120D1F, true)
                px(5, 6, 2, 1, 0xFF4FF08A); px(9, 6, 2, 1, 0xFF4FF08A)
                px(7, 1, 2, 2, 0xFFFFD23F)
                px(4, 11, 8, 4, 0xFF5E6B85)
            }
            2 -> {
                px(0, 0, 16, 16, 0xFF1F1433, true)
                px(3, 4, 10, 10, 0xFFE2D9FF, true)
                px(5, 6, 2, 2, 0xFF1A1230, true); px(9, 6, 2, 2, 0xFF1A1230, true)
                px(6, 10, 4, 1, 0xFFFF5A76)
            }
            else -> {
                px(0, 0, 16, 16, 0xFF1B1236, true)
                px(4, 2, 8, 12, 0xFF9A78E6, true)
                px(5, 3, 6, 4, 0xFF9BBC0F)
                px(5, 9, 2, 2, 0xFF1A1230, true); px(10, 9, 2, 2, 0xFFFF5A76)
            }
        }
    }
}
