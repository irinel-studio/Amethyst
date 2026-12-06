package com.irinelstudio.amethyst.desktop

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color

/** Paleta "Roxo Escuro" do Amethyst, a mesma do app de Android (UiKit.kt). */
object Amy {
    val BgDeep = Color(0xFF07040D)
    val Bg = Color(0xFF0B0713)
    val Panel = Color(0xFF110B1C)
    val Surface = Color(0xFF181026)
    val SurfaceHi = Color(0xFF221733)
    val Stroke = Color(0xFF2B2040)
    val StrokeSoft = Color(0x14FFFFFF)

    val Accent = Color(0xFF9B6CFF)
    val AccentHi = Color(0xFFC6A9FF)
    val AccentDeep = Color(0xFF4E2C9E)

    val Text = Color(0xFFF4EFFF)
    val TextDim = Color(0xFFA99DC6)
    val TextMute = Color(0xFF6C6187)

    val Gold = Color(0xFFE8C36A)
    val Success = Color(0xFF5BE3A0)
    val Danger = Color(0xFFFF5C7A)

    val Gb = Color(0xFF9BBC0F)
    val Gbc = Color(0xFFB794FF)
    val Gba = Color(0xFF6CB8F5)

    fun sysColor(sys: String): Color = when (sys) {
        "gba" -> Gba
        "gbc" -> Gbc
        else -> Gb
    }

    fun sysShort(sys: String): String = when (sys) {
        "gba" -> "GBA"
        "gbc" -> "GBC"
        else -> "GB"
    }
}

@Composable
fun AmethystTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = darkColorScheme(
            primary = Amy.Accent,
            onPrimary = Color.White,
            secondary = Amy.AccentHi,
            background = Amy.Bg,
            onBackground = Amy.Text,
            surface = Amy.Surface,
            onSurface = Amy.Text,
            surfaceVariant = Amy.SurfaceHi,
            onSurfaceVariant = Amy.TextDim,
            outline = Amy.Stroke,
            error = Amy.Danger,
        ),
        content = content
    )
}
