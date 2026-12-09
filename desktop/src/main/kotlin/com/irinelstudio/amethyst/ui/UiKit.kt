// Cópia adaptada de android/app/src/main/java/com/irinelstudio/amethyst/UiKit.kt para a versão de PC.
// Ao mudar o visual no Android, repita a mudança aqui.
package com.irinelstudio.amethyst

import androidx.compose.animation.togetherWith
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** Um tema do app: para qual matiz o roxo vai e quanto muda a saturação e o brilho. */
class AmyThemeDef(val name: String, val hue: Float, val sat: Float = 1f, val accentValue: Float = 1f)

/**
 * Tema escolhido em Ajustes → Sistema → Tema do app. É estado do Compose:
 * trocar [id] recolore o app inteiro na hora. O índice é o salvo em AppSettings.themeId,
 * então só acrescente temas no fim da lista.
 */
object AmyTheme {
    var id by androidx.compose.runtime.mutableIntStateOf(0)

    val all = listOf(
        AmyThemeDef("Ametista", 263f),
        AmyThemeDef("Grafite", 220f, sat = 0.12f, accentValue = 0.9f),
        AmyThemeDef("Índigo", 232f),
        AmyThemeDef("Esmeralda", 154f, accentValue = 0.82f),
        AmyThemeDef("Safira", 210f, accentValue = 0.95f),
        AmyThemeDef("Oceano", 186f, accentValue = 0.85f),
        AmyThemeDef("Rubi", 350f, accentValue = 0.95f),
        AmyThemeDef("Rosa", 322f, sat = 0.85f),
        AmyThemeDef("Âmbar", 38f, accentValue = 0.95f),
        AmyThemeDef("Vulcão", 16f, accentValue = 0.95f),
        AmyThemeDef("Lima", 88f, sat = 0.95f, accentValue = 0.8f),
        AmyThemeDef("Meia-noite", 240f, sat = 0.55f, accentValue = 0.9f)
    )
}

/** Recolore um tom roxo do app para o tema atual. */
fun Color.t(): Color = themedFor(AmyTheme.id)

/**
 * Recolore este tom para o tema [id]. Só mexe em cores na faixa do roxo (matiz 230°–305°);
 * dourado, verde, vermelho e as cores dos consoles ficam iguais.
 */
fun Color.themedFor(id: Int): Color {
    if (id <= 0) return this
    val th = AmyTheme.all.getOrNull(id) ?: return this
    val hsv = java.awt.Color.RGBtoHSB((red * 255).toInt(), (green * 255).toInt(), (blue * 255).toInt(), null)
    hsv[0] *= 360f
    if (hsv[0] < 230f || hsv[0] > 305f || hsv[1] < 0.08f) return this
    // Desloca o matiz mantendo a variação entre os tons (o roxo-base do app é 263°).
    hsv[0] = ((hsv[0] + th.hue - 263f) % 360f + 360f) % 360f
    hsv[1] = (hsv[1] * th.sat).coerceIn(0f, 1f)
    if (hsv[1] > 0.3f) hsv[2] *= th.accentValue
    val rgb = java.awt.Color.HSBtoRGB(hsv[0] / 360f, hsv[1], hsv[2])
    return Color((rgb and 0xFFFFFF) or ((alpha * 255).toInt() shl 24))
}

/**
 * Paleta "Roxo Escuro" do Amethyst. Usada pelos menus e telas de navegação.
 * As cores roxas passam por [t] e seguem o tema de destaque.
 */
object Amy {
    val BgDeep get() = Color(0xFF07040D).t()
    val Bg get() = Color(0xFF0B0713).t()
    val Panel get() = Color(0xFF110B1C).t()
    val Surface get() = Color(0xFF181026).t()
    val SurfaceHi get() = Color(0xFF221733).t()
    val Stroke get() = Color(0xFF2B2040).t()
    val StrokeSoft = Color(0x14FFFFFF)

    val Accent get() = Color(0xFF9B6CFF).t()
    val AccentHi get() = Color(0xFFC6A9FF).t()
    val AccentDeep get() = Color(0xFF4E2C9E).t()

    val Text = Color(0xFFF4EFFF)
    val TextDim get() = Color(0xFFA99DC6).t()
    val TextMute get() = Color(0xFF6C6187).t()

    val Gold = Color(0xFFE8C36A)
    val GoldHi = Color(0xFFFFE6A3)
    val GoldDeep = Color(0xFF9C7631)
    val Success = Color(0xFF5BE3A0)
    val Danger = Color(0xFFFF5C7A)

    val Gb = Color(0xFF9BBC0F)
    val Gbc = Color(0xFFB794FF)
    val Gba = Color(0xFF6CB8F5)
    val Snes = Color(0xFFFF8A5C)
    val Sms = Color(0xFF4D8DFF)
    val Gg = Color(0xFF3FD0C9)
    val Sg = Color(0xFF8D7DFF)

    fun sysColor(sys: String): Color = when (sys) {
        "snes" -> Snes
        "sms" -> Sms
        "gg" -> Gg
        "sg" -> Sg
        "gba" -> Gba
        "gbc" -> Gbc
        else -> Gb
    }

    fun sysName(sys: String): String = when (sys) {
        "snes" -> "Super Nintendo"
        "sms" -> "Master System"
        "gg" -> "Game Gear"
        "sg" -> "SG-1000"
        "gba" -> "Game Boy Advance"
        "gbc" -> "Game Boy Color"
        else -> "Game Boy"
    }

    fun sysShort(sys: String): String = when (sys) {
        "snes" -> "SNES"
        "sms" -> "SMS"
        "gg" -> "GG"
        "sg" -> "SG"
        "gba" -> "GBA"
        "gbc" -> "GBC"
        else -> "GB"
    }
}

/** Clique com "afundar" suave (escala + leve escurecimento), sem ripple quadrado. */
fun Modifier.amyClick(
    enabled: Boolean = true,
    pressedScale: Float = 0.95f,
    onClick: () -> Unit
): Modifier = composed {
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val s by animateFloatAsState(
        targetValue = if (pressed) pressedScale else 1f,
        animationSpec = spring(dampingRatio = 0.55f, stiffness = 700f),
        label = "amyPress"
    )
    this
        .graphicsLayer {
            scaleX = s
            scaleY = s
            alpha = if (pressed) 0.88f else 1f
        }
        .clickable(interactionSource = src, indication = null, enabled = enabled, onClick = onClick)
}

/** Rótulo pequeno em caixa alta, a "voz" tipográfica do app. */
@Composable
fun AmyLabel(text: String, color: Color = Amy.TextMute, modifier: Modifier = Modifier) {
    Text(
        text.uppercase(),
        color = color,
        fontSize = 9.sp,
        fontWeight = FontWeight.Bold,
        letterSpacing = 1.4.sp,
        fontFamily = FontFamily.Monospace,
        maxLines = 1,
        modifier = modifier
    )
}

/** Etiqueta do console (GB / GBC / GBA) com a cor do sistema. */
@Composable
fun SysTag(sys: String, modifier: Modifier = Modifier, long: Boolean = false) {
    val c = Amy.sysColor(sys)
    Row(
        modifier = modifier
            .clip(RoundedCornerShape(6.dp))
            .background(c.copy(alpha = 0.14f))
            .border(1.dp, c.copy(alpha = 0.45f), RoundedCornerShape(6.dp))
            .padding(horizontal = 7.dp, vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Box(Modifier.size(5.dp).clip(RoundedCornerShape(2.dp)).background(c))
        Text(
            if (long) Amy.sysName(sys).uppercase() else Amy.sysShort(sys),
            color = c,
            fontSize = 9.sp,
            fontWeight = FontWeight.ExtraBold,
            letterSpacing = 0.8.sp,
            maxLines = 1
        )
    }
}

enum class AmyButtonKind { Primary, Secondary, Gold, Danger, Ghost }

@Composable
fun AmyButton(
    text: String,
    modifier: Modifier = Modifier,
    kind: AmyButtonKind = AmyButtonKind.Secondary,
    glyph: Glyph? = null,
    compact: Boolean = false,
    onClick: () -> Unit
) {
    val (bg, fg, stroke) = when (kind) {
        AmyButtonKind.Primary -> Triple(Amy.Text, Amy.Bg, Color.Transparent)
        AmyButtonKind.Gold -> Triple(Amy.Gold.copy(alpha = 0.16f), Amy.Gold, Amy.Gold.copy(alpha = 0.5f))
        AmyButtonKind.Danger -> Triple(Amy.Danger.copy(alpha = 0.16f), Amy.Danger, Amy.Danger.copy(alpha = 0.55f))
        AmyButtonKind.Ghost -> Triple(Color.Transparent, Amy.TextDim, Amy.Stroke)
        AmyButtonKind.Secondary -> Triple(Amy.SurfaceHi, Amy.Text, Amy.StrokeSoft)
    }
    val shape = RoundedCornerShape(if (compact) 9.dp else 11.dp)
    Row(
        modifier = modifier
            .amyClick(onClick = onClick)
            .clip(shape)
            .background(bg)
            .border(1.dp, stroke, shape)
            .padding(horizontal = if (compact) 10.dp else 14.dp, vertical = if (compact) 6.dp else 9.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally)
    ) {
        if (glyph != null) AmyGlyph(glyph, fg, Modifier.size(if (compact) 12.dp else 14.dp))
        Text(text, color = fg, fontSize = if (compact) 11.sp else 12.sp, fontWeight = FontWeight.Bold, maxLines = 1)
    }
}

/** Botão quadrado só com ícone (barras de ferramentas). */
@Composable
fun AmyIconToggle(glyph: Glyph, active: Boolean, activeColor: Color = Amy.Accent, size: Dp = 34.dp, onClick: () -> Unit) {
    val shape = RoundedCornerShape(10.dp)
    Box(
        modifier = Modifier
            .amyClick(onClick = onClick)
            .size(size)
            .clip(shape)
            .background(if (active) activeColor.copy(alpha = 0.2f) else Amy.Surface)
            .border(1.dp, if (active) activeColor.copy(alpha = 0.7f) else Amy.StrokeSoft, shape),
        contentAlignment = Alignment.Center
    ) {
        AmyGlyph(glyph, if (active) activeColor else Amy.TextDim, Modifier.size(size * 0.45f))
    }
}

enum class Glyph { Home, Library, Profile, Settings, Search, Play, Star, Grid, Carousel, Sort, Save, Back, Close, Image, Trash, Refresh }

/** Ícones desenhados à mão em traço fino, para o app não depender de pacote de ícones genérico. */
@Composable
fun AmyGlyph(kind: Glyph, color: Color, modifier: Modifier = Modifier) {
    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        val sw = (w * 0.11f).coerceAtLeast(1.5f)
        val st = Stroke(width = sw, cap = StrokeCap.Round, join = StrokeJoin.Round)
        fun line(x1: Float, y1: Float, x2: Float, y2: Float) =
            drawLine(color, Offset(w * x1, h * y1), Offset(w * x2, h * y2), sw, StrokeCap.Round)
        when (kind) {
            Glyph.Home -> {
                val p = Path().apply {
                    moveTo(w * 0.12f, h * 0.48f); lineTo(w * 0.5f, h * 0.14f); lineTo(w * 0.88f, h * 0.48f)
                    moveTo(w * 0.22f, h * 0.4f); lineTo(w * 0.22f, h * 0.86f); lineTo(w * 0.78f, h * 0.86f); lineTo(w * 0.78f, h * 0.4f)
                }
                drawPath(p, color, style = st)
                drawRoundRect(color, Offset(w * 0.42f, h * 0.6f), Size(w * 0.16f, h * 0.26f), CornerRadius(w * 0.03f))
            }
            Glyph.Library -> {
                drawRoundRect(color, Offset(w * 0.12f, h * 0.16f), Size(w * 0.22f, h * 0.68f), CornerRadius(w * 0.05f), style = st)
                drawRoundRect(color, Offset(w * 0.42f, h * 0.16f), Size(w * 0.22f, h * 0.68f), CornerRadius(w * 0.05f), style = st)
                val p = Path().apply {
                    moveTo(w * 0.7f, h * 0.22f); lineTo(w * 0.88f, h * 0.18f); lineTo(w * 0.94f, h * 0.8f); lineTo(w * 0.76f, h * 0.84f); close()
                }
                drawPath(p, color, style = st)
            }
            Glyph.Profile -> {
                drawCircle(color, w * 0.17f, Offset(w * 0.5f, h * 0.34f), style = st)
                val p = Path().apply {
                    moveTo(w * 0.16f, h * 0.86f)
                    cubicTo(w * 0.2f, h * 0.6f, w * 0.8f, h * 0.6f, w * 0.84f, h * 0.86f)
                }
                drawPath(p, color, style = st)
            }
            Glyph.Settings -> {
                line(0.14f, 0.28f, 0.86f, 0.28f); line(0.14f, 0.72f, 0.86f, 0.72f)
                drawCircle(Amy.Bg, w * 0.11f, Offset(w * 0.36f, h * 0.28f))
                drawCircle(color, w * 0.11f, Offset(w * 0.36f, h * 0.28f), style = st)
                drawCircle(Amy.Bg, w * 0.11f, Offset(w * 0.64f, h * 0.72f))
                drawCircle(color, w * 0.11f, Offset(w * 0.64f, h * 0.72f), style = st)
            }
            Glyph.Search -> {
                drawCircle(color, w * 0.26f, Offset(w * 0.44f, h * 0.44f), style = st)
                line(0.64f, 0.64f, 0.86f, 0.86f)
            }
            Glyph.Play -> {
                val p = Path().apply {
                    moveTo(w * 0.3f, h * 0.18f); lineTo(w * 0.82f, h * 0.5f); lineTo(w * 0.3f, h * 0.82f); close()
                }
                drawPath(p, color)
            }
            Glyph.Star -> {
                val cx = w / 2f
                val cy = h * 0.53f
                val ro = w * 0.44f
                val ri = w * 0.19f
                val p = Path()
                for (i in 0 until 10) {
                    val r = if (i % 2 == 0) ro else ri
                    val a = Math.toRadians((-90 + i * 36).toDouble())
                    val x = cx + (r * Math.cos(a)).toFloat()
                    val y = cy + (r * Math.sin(a)).toFloat()
                    if (i == 0) p.moveTo(x, y) else p.lineTo(x, y)
                }
                p.close()
                drawPath(p, color)
            }
            Glyph.Grid -> {
                val s = w * 0.3f
                listOf(0.14f to 0.14f, 0.56f to 0.14f, 0.14f to 0.56f, 0.56f to 0.56f).forEach { (x, y) ->
                    drawRoundRect(color, Offset(w * x, h * y), Size(s, s), CornerRadius(w * 0.06f), style = st)
                }
            }
            Glyph.Carousel -> {
                drawRoundRect(color, Offset(w * 0.28f, h * 0.2f), Size(w * 0.44f, h * 0.6f), CornerRadius(w * 0.07f), style = st)
                line(0.1f, 0.3f, 0.1f, 0.7f); line(0.9f, 0.3f, 0.9f, 0.7f)
            }
            Glyph.Sort -> {
                line(0.3f, 0.16f, 0.3f, 0.84f); line(0.14f, 0.32f, 0.3f, 0.16f); line(0.46f, 0.32f, 0.3f, 0.16f)
                line(0.7f, 0.16f, 0.7f, 0.84f); line(0.54f, 0.68f, 0.7f, 0.84f); line(0.86f, 0.68f, 0.7f, 0.84f)
            }
            Glyph.Save -> {
                val p = Path().apply {
                    moveTo(w * 0.16f, h * 0.14f); lineTo(w * 0.7f, h * 0.14f); lineTo(w * 0.86f, h * 0.3f)
                    lineTo(w * 0.86f, h * 0.86f); lineTo(w * 0.16f, h * 0.86f); close()
                }
                drawPath(p, color, style = st)
                drawRect(color, Offset(w * 0.32f, h * 0.58f), Size(w * 0.36f, h * 0.2f), style = st)
            }
            Glyph.Back -> {
                line(0.62f, 0.18f, 0.3f, 0.5f); line(0.3f, 0.5f, 0.62f, 0.82f)
            }
            Glyph.Close -> {
                line(0.24f, 0.24f, 0.76f, 0.76f); line(0.76f, 0.24f, 0.24f, 0.76f)
            }
            Glyph.Image -> {
                drawRoundRect(color, Offset(w * 0.12f, h * 0.18f), Size(w * 0.76f, h * 0.64f), CornerRadius(w * 0.08f), style = st)
                val p = Path().apply {
                    moveTo(w * 0.2f, h * 0.74f); lineTo(w * 0.42f, h * 0.5f); lineTo(w * 0.58f, h * 0.64f); lineTo(w * 0.66f, h * 0.56f); lineTo(w * 0.8f, h * 0.74f)
                }
                drawPath(p, color, style = st)
            }
            Glyph.Trash -> {
                line(0.16f, 0.26f, 0.84f, 0.26f); line(0.4f, 0.14f, 0.6f, 0.14f)
                val p = Path().apply {
                    moveTo(w * 0.24f, h * 0.26f); lineTo(w * 0.3f, h * 0.86f); lineTo(w * 0.7f, h * 0.86f); lineTo(w * 0.76f, h * 0.26f)
                }
                drawPath(p, color, style = st)
            }
            Glyph.Refresh -> {
                drawArc(color, 30f, 280f, false, Offset(w * 0.18f, h * 0.18f), Size(w * 0.64f, h * 0.64f), style = st)
                line(0.82f, 0.22f, 0.82f, 0.42f); line(0.82f, 0.42f, 0.62f, 0.42f)
            }
        }
    }
}

/** Entrada escalonada: o elemento sobe e aparece com um pequeno atraso por índice. */
fun Modifier.amyEnter(index: Int, distance: Dp = 18.dp): Modifier = composed {
    val a = remember { androidx.compose.animation.core.Animatable(0f) }
    androidx.compose.runtime.LaunchedEffect(Unit) {
        kotlinx.coroutines.delay(index * 55L)
        a.animateTo(1f, androidx.compose.animation.core.tween(420, easing = androidx.compose.animation.core.FastOutSlowInEasing))
    }
    this.graphicsLayer {
        alpha = a.value
        translationY = (1f - a.value) * distance.toPx()
    }
}

/** Nível do perfil, mesma fórmula do Cartão do Jogador. */
fun playerLevel(games: List<GameMeta>): Int {
    val mins = games.sumOf { it.playedMs } / 60000L
    return (1 + (mins / 10).toInt() + games.size).coerceAtMost(99)
}

/** Tom do aviso: define a cor e o ícone do balão. */
enum class ToastTone { Success, Danger, Info }

/** Descobre o tom pelo texto, para nenhum ponto do app precisar dizer o tipo do aviso. */
fun toastToneOf(msg: String): ToastTone {
    val m = msg.lowercase()
    val bad = listOf("erro", "falha", "inválid", "vazio", "não encontrad", "não possui", "sem histórico", "desconectado")
    if (bad.any { it in m }) return ToastTone.Danger
    val good = listOf("salvo", "salva", "carregado", "importado", "exportado", "restaurad", "conectado", "adicionad",
        "ativada", "criada", "mapeado", "reiniciado", "limpos", "separado", "ganharam", "voltou")
    if (good.any { it in m }) return ToastTone.Success
    return ToastTone.Info
}

/**
 * Aviso flutuante do Amethyst (ex.: "Slot 1 carregado"). Desce do topo com uma mola,
 * troca de texto com uma transição suave se outro aviso chegar e sobe de volta ao sumir.
 * A linha fina embaixo encolhe mostrando quanto tempo falta.
 */
@Composable
fun AmyToast(message: String, visible: Boolean, seq: Int, durationMs: Int, modifier: Modifier = Modifier) {
    androidx.compose.animation.AnimatedVisibility(
        visible = visible,
        modifier = modifier,
        enter = androidx.compose.animation.slideInVertically(
            spring(dampingRatio = 0.62f, stiffness = 420f)
        ) { -it * 2 } + androidx.compose.animation.fadeIn(androidx.compose.animation.core.tween(180)) +
            androidx.compose.animation.scaleIn(spring(dampingRatio = 0.62f, stiffness = 420f), initialScale = 0.82f),
        exit = androidx.compose.animation.slideOutVertically(
            androidx.compose.animation.core.tween(260, easing = androidx.compose.animation.core.FastOutLinearInEasing)
        ) { -it * 2 } + androidx.compose.animation.fadeOut(androidx.compose.animation.core.tween(220)) +
            androidx.compose.animation.scaleOut(androidx.compose.animation.core.tween(260), targetScale = 0.9f)
    ) {
        androidx.compose.animation.AnimatedContent(
            targetState = message,
            transitionSpec = {
                (androidx.compose.animation.slideInVertically(androidx.compose.animation.core.tween(220)) { it / 2 } +
                    androidx.compose.animation.fadeIn(androidx.compose.animation.core.tween(220))) togetherWith
                    (androidx.compose.animation.slideOutVertically(androidx.compose.animation.core.tween(180)) { -it / 2 } +
                        androidx.compose.animation.fadeOut(androidx.compose.animation.core.tween(160))) using
                    androidx.compose.animation.SizeTransform(clip = false)
            },
            contentAlignment = Alignment.Center,
            label = "toast"
        ) { msg ->
            val tone = toastToneOf(msg)
            val toneColor = when (tone) {
                ToastTone.Success -> Amy.Success
                ToastTone.Danger -> Amy.Danger
                ToastTone.Info -> Amy.AccentHi
            }
            val shape = RoundedCornerShape(999.dp)
            // Barra de tempo restante; reinicia a cada novo aviso.
            val life = remember(seq) { androidx.compose.animation.core.Animatable(1f) }
            androidx.compose.runtime.LaunchedEffect(seq) {
                life.animateTo(0f, androidx.compose.animation.core.tween(durationMs, easing = androidx.compose.animation.core.LinearEasing))
            }
            Box(
                modifier = Modifier
                    .padding(horizontal = 24.dp)
                    .clip(shape)
                    .background(
                        androidx.compose.ui.graphics.Brush.verticalGradient(listOf(Amy.SurfaceHi, Amy.Panel)),
                        shape
                    )
                    .border(1.dp, androidx.compose.ui.graphics.Brush.horizontalGradient(
                        listOf(toneColor.copy(alpha = 0.75f), Amy.Accent.copy(alpha = 0.35f))
                    ), shape)
            ) {
                Row(
                    modifier = Modifier.padding(start = 8.dp, end = 18.dp, top = 7.dp, bottom = 7.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Box(
                        modifier = Modifier
                            .size(24.dp)
                            .background(toneColor.copy(alpha = 0.16f), androidx.compose.foundation.shape.CircleShape)
                            .border(1.dp, toneColor.copy(alpha = 0.55f), androidx.compose.foundation.shape.CircleShape),
                        contentAlignment = Alignment.Center
                    ) {
                        Canvas(Modifier.size(12.dp)) {
                            val w = size.width
                            val h = size.height
                            val st = Stroke(width = w * 0.17f, cap = StrokeCap.Round, join = StrokeJoin.Round)
                            when (tone) {
                                ToastTone.Success -> drawPath(Path().apply {
                                    moveTo(w * 0.12f, h * 0.55f); lineTo(w * 0.4f, h * 0.82f); lineTo(w * 0.9f, h * 0.2f)
                                }, toneColor, style = st)
                                ToastTone.Danger -> {
                                    drawLine(toneColor, Offset(w / 2, h * 0.1f), Offset(w / 2, h * 0.58f), st.width, StrokeCap.Round)
                                    drawCircle(toneColor, w * 0.1f, Offset(w / 2, h * 0.88f))
                                }
                                ToastTone.Info -> drawPath(Path().apply {
                                    // gema (losango) do Amethyst
                                    moveTo(w / 2, 0f); lineTo(w, h / 2); lineTo(w / 2, h); lineTo(0f, h / 2); close()
                                }, toneColor)
                            }
                        }
                    }
                    Text(
                        msg,
                        color = Amy.Text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.sp,
                        maxLines = 2
                    )
                }
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomStart)
                        .padding(horizontal = 16.dp)
                        .fillMaxWidth(life.value.coerceIn(0f, 1f))
                        .height(2.dp)
                        .background(toneColor.copy(alpha = 0.7f), RoundedCornerShape(999.dp))
                )
            }
        }
    }
}

