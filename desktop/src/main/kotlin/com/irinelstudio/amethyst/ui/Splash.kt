// Animação de entrada, a mesma do Android (MainActivity.kt): a gema "glitch" entra tremendo,
// assenta no logo final, o nome é digitado com separação de cor e a tela sai com fade + leve zoom.
package com.irinelstudio.amethyst

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleOut
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

@Composable
fun AmethystSplash(showSplash: Boolean, onDone: () -> Unit) {
    AnimatedVisibility(
        visible = showSplash,
        exit = fadeOut(tween(380)) + scaleOut(targetScale = 1.08f, animationSpec = tween(380))
    ) {
        val progress = remember { Animatable(0f) }
        LaunchedEffect(Unit) {
            progress.animateTo(1f, tween(1700, easing = androidx.compose.animation.core.LinearEasing))
            onDone()
        }
        val t = progress.value
        // Ruído determinístico por "quadro" de 45 ms, para o tremor não depender do FPS da tela.
        val tick = (t * 1700f / 45f).toInt()
        fun noise(i: Int): Float {
            var x = (tick * 374761393 + i * 668265263)
            x = (x xor (x ushr 13)) * 1274126177
            return ((x xor (x ushr 16)) and 0xFFFF) / 32767.5f - 1f
        }
        fun seg(a: Float, b: Float) = ((t - a) / (b - a)).coerceIn(0f, 1f)
        val settle = seg(0f, 0.34f)                       // 0..580 ms: a gema assenta
        val blip = t in 0.74f..0.78f                       // pequeno glitch antes de sair
        val shake = (1f - settle) * (1f - settle) * 9f + (if (blip) 3f else 0f)
        val gemOffsets = FloatArray(5) { noise(it) * shake }
        val gemGlitch = 1f + (1f - settle) * 1.6f + (if (blip) 0.8f else 0f)
        val gemAlpha = if (settle < 1f && noise(9) > 0.55f) 0.35f else seg(0f, 0.08f)
        val gemScale = 0.82f + 0.18f * FastOutSlowInEasing.transform(settle)
        val glow = seg(0.28f, 0.5f) * (0.85f + 0.15f * kotlin.math.sin(t * 18f))
        val title = "AMETHYST"
        val typed = (seg(0.36f, 0.62f) * title.length).toInt()
        val titleSplit = (1f - seg(0.36f, 0.7f)) * 3f + (if (blip) 2f else 0f)
        val sub = FastOutSlowInEasing.transform(seg(0.6f, 0.78f))
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Color(0xFF07050D).t())
                .clickable { onDone() },
            contentAlignment = Alignment.Center
        ) {
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                Box(contentAlignment = Alignment.Center, modifier = Modifier.size(190.dp)) {
                    // Brilho roxo atrás da gema
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .graphicsLayer { alpha = glow }
                            .background(
                                androidx.compose.ui.graphics.Brush.radialGradient(
                                    listOf(Color(0x807A4BE8).t(), Color(0x2A5A2BBE).t(), Color.Transparent)
                                )
                            )
                    )
                    AmethystGemIcon(
                        modifier = Modifier
                            .size(124.dp)
                            .graphicsLayer {
                                scaleX = gemScale
                                scaleY = gemScale
                                alpha = gemAlpha
                            },
                        glitch = gemGlitch,
                        offsets = gemOffsets
                    )
                }
                Box(contentAlignment = Alignment.Center) {
                    // Completa com espaços (fonte monoespaçada) para o texto não "andar" enquanto é digitado.
                    val shown = (title.take(typed) + if (typed in 1 until title.length && (tick % 2 == 0)) "_" else "")
                        .padEnd(title.length, ' ')
                    if (titleSplit > 0.05f) {
                        Text(shown, color = Color(0xB3FF4FD8), fontSize = 34.sp, fontWeight = FontWeight.ExtraBold,
                            fontFamily = FontFamily.Monospace, letterSpacing = 5.sp,
                            modifier = Modifier.graphicsLayer { translationX = -titleSplit * density })
                        Text(shown, color = Color(0xB338E1FF), fontSize = 34.sp, fontWeight = FontWeight.ExtraBold,
                            fontFamily = FontFamily.Monospace, letterSpacing = 5.sp,
                            modifier = Modifier.graphicsLayer { translationX = titleSplit * density })
                    }
                    Text(shown, color = Color(0xFFE6D6FF).t(), fontSize = 34.sp, fontWeight = FontWeight.ExtraBold,
                        fontFamily = FontFamily.Monospace, letterSpacing = 5.sp)
                }
                Text(
                    "GAME BOY · COLOR · ADVANCE",
                    color = Color(0xFF8E7FB5).t(),
                    fontSize = 12.sp,
                    fontWeight = FontWeight.Bold,
                    letterSpacing = 2.sp,
                    modifier = Modifier.graphicsLayer {
                        alpha = sub
                        translationY = (1f - sub) * 10f * density
                    }
                )
            }
        }
    }
}
