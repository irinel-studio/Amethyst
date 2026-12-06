package com.irinelstudio.amethyst.desktop

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import com.irinelstudio.amethyst.Amy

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
