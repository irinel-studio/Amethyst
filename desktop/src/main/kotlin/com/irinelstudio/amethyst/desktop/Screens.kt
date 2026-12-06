package com.irinelstudio.amethyst.desktop

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.hoverable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsHoveredAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.automirrored.filled.VolumeOff
import androidx.compose.material.icons.automirrored.filled.VolumeUp
import androidx.compose.material.icons.filled.Download
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.FolderOpen
import androidx.compose.material.icons.filled.Fullscreen
import androidx.compose.material.icons.filled.FullscreenExit
import androidx.compose.material.icons.filled.Pause
import androidx.compose.material.icons.filled.PlayArrow
import androidx.compose.material.icons.filled.RestartAlt
import androidx.compose.material.icons.filled.Save
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.SportsEsports
import androidx.compose.material3.Icon
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asComposeImageBitmap
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.onPointerEvent
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import org.jetbrains.skia.Bitmap
import org.jetbrains.skia.ColorAlphaType
import org.jetbrains.skia.ColorType
import org.jetbrains.skia.ImageInfo
import kotlin.math.floor
import kotlin.math.min
import kotlin.math.roundToInt

val filterNames = listOf("Pixelado", "Suave", "Nítido", "Scale2x", "xBR 2x", "xBR 4x")

// ---------------------------------------------------------------- Biblioteca

@Composable
fun HomeScreen(app: AppState) {
    var showSettings by remember { mutableStateOf(false) }
    Box(
        Modifier.fillMaxSize().background(
            Brush.verticalGradient(listOf(Amy.Panel, Amy.Bg, Amy.BgDeep))
        )
    ) {
        Column(Modifier.fillMaxSize().padding(horizontal = 36.dp, vertical = 28.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                GemMark(Modifier.size(44.dp))
                Spacer(Modifier.width(14.dp))
                Column {
                    Text("Amethyst", color = Amy.Text, fontSize = 30.sp, fontWeight = FontWeight.Bold)
                    Text(
                        "GAME BOY · COLOR · ADVANCE",
                        color = Amy.TextMute, fontSize = 11.sp, fontWeight = FontWeight.Bold, letterSpacing = 2.sp
                    )
                }
                Spacer(Modifier.weight(1f))
                AmyButton("Abrir jogo", Icons.Filled.FolderOpen, primary = true) {
                    chooseRomFile()?.let { app.play(RomFiles.describe(it)) }
                }
                Spacer(Modifier.width(10.dp))
                AmyButton("Pasta de jogos", Icons.Filled.Folder) {
                    chooseFolder(app.settings.romFolder)?.let {
                        app.settings.romFolder = it.absolutePath
                        app.settings.save()
                        app.refreshLibrary()
                    }
                }
                Spacer(Modifier.width(10.dp))
                IconPill(Icons.Filled.Settings, "Configurações") { showSettings = true }
            }
            Spacer(Modifier.height(26.dp))
            val lib = app.library
            if (lib.isEmpty()) {
                EmptyLibrary(Modifier.weight(1f))
            } else {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("Seus jogos", color = Amy.Text, fontSize = 18.sp, fontWeight = FontWeight.SemiBold)
                    Spacer(Modifier.width(10.dp))
                    Text("${lib.size}", color = Amy.TextMute, fontSize = 14.sp)
                    Spacer(Modifier.weight(1f))
                    if (app.settings.romFolder.isNotBlank()) {
                        Text(app.settings.romFolder, color = Amy.TextMute, fontSize = 12.sp, maxLines = 1, overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.widthIn(max = 420.dp))
                    }
                }
                Spacer(Modifier.height(14.dp))
                LazyVerticalGrid(
                    columns = GridCells.Adaptive(220.dp),
                    modifier = Modifier.weight(1f),
                    horizontalArrangement = Arrangement.spacedBy(14.dp),
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                    contentPadding = PaddingValues(bottom = 16.dp)
                ) {
                    items(lib, key = { it.file.absolutePath }) { GameCard(it) { app.play(it) } }
                }
            }
            ControlsHint(app)
        }
        if (showSettings) SettingsPanel(app) { showSettings = false }
    }
}

@Composable
private fun EmptyLibrary(modifier: Modifier) {
    Box(modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Icon(Icons.Filled.SportsEsports, null, tint = Amy.AccentDeep, modifier = Modifier.size(72.dp))
            Spacer(Modifier.height(12.dp))
            Text("Nenhum jogo ainda", color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.SemiBold)
            Spacer(Modifier.height(6.dp))
            Text(
                "Clique em \"Abrir jogo\" para escolher um arquivo .gb, .gbc, .gba ou .zip,\nou em \"Pasta de jogos\" para mostrar todos os jogos de uma pasta.",
                color = Amy.TextDim, fontSize = 14.sp, lineHeight = 21.sp,
                textAlign = androidx.compose.ui.text.style.TextAlign.Center
            )
        }
    }
}

@Composable
private fun GameCard(entry: RomEntry, onClick: () -> Unit) {
    val hover = remember { MutableInteractionSource() }
    val hovered by hover.collectIsHoveredAsState()
    val sys = Amy.sysColor(entry.system)
    Column(
        Modifier.clip(RoundedCornerShape(14.dp))
            .background(if (hovered) Amy.SurfaceHi else Amy.Surface)
            .border(1.dp, if (hovered) Amy.Accent else Amy.Stroke, RoundedCornerShape(14.dp))
            .hoverable(hover)
            .clickable(onClick = onClick)
            .padding(14.dp)
    ) {
        Box(
            Modifier.fillMaxWidth().height(96.dp).clip(RoundedCornerShape(10.dp))
                .background(Brush.linearGradient(listOf(sys.copy(alpha = 0.35f), Amy.BgDeep))),
            contentAlignment = Alignment.Center
        ) {
            Text(Amy.sysShort(entry.system), color = sys, fontSize = 30.sp, fontWeight = FontWeight.Black, letterSpacing = 3.sp)
            if (hovered) {
                Box(Modifier.align(Alignment.BottomEnd).padding(8.dp).size(34.dp).clip(CircleShape).background(Amy.Accent),
                    contentAlignment = Alignment.Center) {
                    Icon(Icons.Filled.PlayArrow, "Jogar", tint = Color.White)
                }
            }
        }
        Spacer(Modifier.height(10.dp))
        Text(entry.title, color = Amy.Text, fontSize = 14.sp, fontWeight = FontWeight.SemiBold, maxLines = 2, overflow = TextOverflow.Ellipsis)
        Spacer(Modifier.height(2.dp))
        Text(entry.file.name, color = Amy.TextMute, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun ControlsHint(app: AppState) {
    @Suppress("UNUSED_VARIABLE") val v = app.settingsVersion
    val k = app.settings.keys
    fun n(id: String) = Bindings.keyName(k[id]).removePrefix("Seta para ").replaceFirstChar { it.uppercase() }
    Row(
        Modifier.fillMaxWidth().padding(top = 10.dp).clip(RoundedCornerShape(10.dp)).background(Amy.Panel)
            .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(10.dp)).padding(horizontal = 16.dp, vertical = 10.dp),
        horizontalArrangement = Arrangement.spacedBy(18.dp)
    ) {
        listOf(
            "${n("up")} ${n("down")} ${n("left")} ${n("right")}" to "Direções", "${n("a")} / ${n("b")}" to "A / B",
            n("start") to "Start", n("select") to "Select", "${n("l")} / ${n("r")}" to "L / R",
            n("fast") to "Acelerar", n("rewind") to "Voltar no tempo",
            "F5 / F8" to "Salvar / carregar estado", "Esc" to "Pausar", "F11" to "Tela cheia"
        ).forEach { (k, v) ->
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(k, color = Amy.AccentHi, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                Spacer(Modifier.width(5.dp))
                Text(v, color = Amy.TextDim, fontSize = 11.sp)
            }
        }
    }
}

// ---------------------------------------------------------------- Jogo

@OptIn(ExperimentalComposeUiApi::class)
@Composable
fun GameScreen(app: AppState, toggleFullscreen: () -> Unit) {
    val settings = app.settings
    var image by remember { mutableStateOf<ImageBitmap?>(null) }
    var srcSize by remember { mutableStateOf(IntSize(160, 144)) }
    var frameTick by remember { mutableLongStateOf(0L) }
    var lastMove by remember { mutableLongStateOf(System.currentTimeMillis()) }
    var barVisible by remember { mutableStateOf(true) }
    var showSettings by remember { mutableStateOf(false) }

    // Laço da tela: copia o quadro novo do emulador e redesenha.
    LaunchedEffect(Unit) {
        val buf = ByteArray(960 * 640 * 4)
        var bitmap: Bitmap? = null
        var frames = 0L
        while (true) {
            withFrameNanos { }
            frames++
            val now = System.currentTimeMillis()
            app.emu.tick(now, frames)
            val r = NativeCore.copyFrame(buf, settings.filter)
            if (r != 0) {
                val w = r ushr 16
                val h = r and 0xFFFF
                var bmp = bitmap
                if (bmp == null || bmp.width != w || bmp.height != h) {
                    bmp?.close()
                    bmp = Bitmap().apply { allocPixels(ImageInfo(w, h, ColorType.RGBA_8888, ColorAlphaType.OPAQUE)) }
                    bitmap = bmp
                    image = bmp.asComposeImageBitmap()
                    srcSize = IntSize(w, h)
                }
                bmp.installPixels(bmp.imageInfo, buf, w * 4)
                bmp.notifyPixelsChanged()
                frameTick++
            }
            barVisible = app.paused || now - lastMove < 2500
        }
    }

    Box(
        Modifier.fillMaxSize().background(Color.Black)
            .onPointerEvent(PointerEventType.Move) { lastMove = System.currentTimeMillis() }
    ) {
        Canvas(Modifier.fillMaxSize()) {
            frameTick // lê o contador para redesenhar a cada quadro novo
            val img = image ?: return@Canvas
            val sw = srcSize.width.toFloat()
            val sh = srcSize.height.toFloat()
            // Proporção da tela do console (o filtro pode ampliar, mas a proporção é a mesma).
            var scale = min(size.width / sw, size.height / sh)
            if (settings.integerScale) {
                val base = if (app.emu.system == "gba") 240f else 160f
                val factor = sw / base
                val intScale = floor(scale * factor).coerceAtLeast(1f)
                scale = intScale / factor
            }
            val dw = (sw * scale).roundToInt()
            val dh = (sh * scale).roundToInt()
            val quality = if (settings.filter == 0) FilterQuality.None else FilterQuality.Low
            drawImage(
                img,
                srcOffset = IntOffset.Zero,
                srcSize = srcSize,
                dstOffset = IntOffset(((size.width - dw) / 2).roundToInt(), ((size.height - dh) / 2).roundToInt()),
                dstSize = IntSize(dw, dh),
                filterQuality = quality
            )
        }

        AnimatedVisibility(barVisible && !app.paused, enter = fadeIn(), exit = fadeOut(), modifier = Modifier.align(Alignment.TopCenter)) {
            GameTopBar(app, toggleFullscreen, onSettings = { app.pause(true); showSettings = true })
        }

        if (app.paused && !showSettings) {
            PauseMenu(app, onSettings = { showSettings = true })
        }
        if (showSettings) SettingsPanel(app) { showSettings = false }
    }
}

@Composable
private fun GameTopBar(app: AppState, toggleFullscreen: () -> Unit, onSettings: () -> Unit) {
    Row(
        Modifier.fillMaxWidth()
            .background(Brush.verticalGradient(listOf(Color(0xE607040D), Color(0x0007040D))))
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        IconPill(Icons.AutoMirrored.Filled.ArrowBack, "Voltar à biblioteca") { app.backToLibrary() }
        Spacer(Modifier.width(12.dp))
        val rom = app.emu.rom
        if (rom != null) {
            SystemBadge(app.emu.system)
            Spacer(Modifier.width(8.dp))
            Text(rom.title, color = Amy.Text, fontSize = 15.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis,
                modifier = Modifier.widthIn(max = 380.dp))
        }
        Spacer(Modifier.weight(1f))
        IconPill(Icons.Filled.Pause, "Pausar (Esc)") { app.pause(true) }
        Spacer(Modifier.width(8.dp))
        IconPill(Icons.Filled.Save, "Salvar estado (F5)") { app.saveState() }
        Spacer(Modifier.width(8.dp))
        IconPill(Icons.Filled.Download, "Carregar estado (F8)") { app.loadState() }
        Spacer(Modifier.width(8.dp))
        val muted = app.settingsVersion >= 0 && app.settings.mute
        IconPill(if (muted) Icons.AutoMirrored.Filled.VolumeOff else Icons.AutoMirrored.Filled.VolumeUp, if (muted) "Ligar o som" else "Tirar o som") {
            app.settings.mute = !app.settings.mute
            app.changed()
        }
        Spacer(Modifier.width(8.dp))
        IconPill(if (app.fullscreen) Icons.Filled.FullscreenExit else Icons.Filled.Fullscreen, "Tela cheia (F11)") { toggleFullscreen() }
        Spacer(Modifier.width(8.dp))
        IconPill(Icons.Filled.Settings, "Configurações", onClick = onSettings)
    }
}

@Composable
private fun PauseMenu(app: AppState, onSettings: () -> Unit) {
    Box(Modifier.fillMaxSize().background(Color(0xB307040D)).clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) { },
        contentAlignment = Alignment.Center) {
        Column(
            Modifier.width(340.dp).clip(RoundedCornerShape(18.dp)).background(Amy.Panel)
                .border(1.dp, Amy.Stroke, RoundedCornerShape(18.dp)).padding(22.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Text("Pausado", color = Amy.Text, fontSize = 22.sp, fontWeight = FontWeight.Bold)
            app.emu.rom?.let { Text(it.title, color = Amy.TextDim, fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis) }
            Spacer(Modifier.height(4.dp))
            MenuItem("Continuar", Icons.Filled.PlayArrow, "Esc", primary = true) { app.pause(false) }
            MenuItem("Salvar estado (espaço ${app.stateSlot + 1})", Icons.Filled.Save, "F5") { app.saveState() }
            MenuItem("Carregar estado (espaço ${app.stateSlot + 1})", Icons.Filled.Download, "F8") { app.loadState(); app.pause(false) }
            MenuItem("Reiniciar o jogo", Icons.Filled.RestartAlt, "F2") { app.emu.reset(); app.pause(false) }
            MenuItem("Configurações", Icons.Filled.Settings, null, onClick = onSettings)
            MenuItem("Voltar à biblioteca", Icons.AutoMirrored.Filled.ArrowBack, null) { app.backToLibrary() }
        }
    }
}

// ---------------------------------------------------------------- Configurações

@Composable
fun SettingsPanel(app: AppState, onClose: () -> Unit) {
    val s = app.settings
    @Suppress("UNUSED_VARIABLE") val v = app.settingsVersion // redesenha quando algo muda
    Box(
        Modifier.fillMaxSize().background(Color(0xB307040D))
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) { onClose() },
        contentAlignment = Alignment.Center
    ) {
        Column(
            Modifier.width(520.dp).clip(RoundedCornerShape(18.dp)).background(Amy.Panel)
                .border(1.dp, Amy.Stroke, RoundedCornerShape(18.dp))
                .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null) { }
                .padding(24.dp)
                .verticalScroll(rememberScrollState())
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("Configurações", color = Amy.Text, fontSize = 22.sp, fontWeight = FontWeight.Bold)
                Spacer(Modifier.weight(1f))
                AmyButton("Fechar", null, primary = true, onClick = onClose)
            }
            Spacer(Modifier.height(18.dp))
            SectionTitle("Imagem")
            Text("Filtro", color = Amy.TextDim, fontSize = 13.sp)
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                filterNames.forEachIndexed { i, name ->
                    Chip(name, selected = s.filter == i) { s.filter = i; app.changed() }
                }
            }
            Spacer(Modifier.height(12.dp))
            ToggleRow("Cores de tela LCD", "Imita as cores mais suaves da tela original.", s.lcdColor) { s.lcdColor = it; app.changed() }
            ToggleRow("Ampliação inteira", "Só amplia em múltiplos exatos: pixels todos do mesmo tamanho, com bordas pretas.", s.integerScale) {
                s.integerScale = it; app.changed()
            }
            Spacer(Modifier.height(10.dp))
            SectionTitle("Som")
            ToggleRow("Som ligado", null, !s.mute) { s.mute = !it; app.changed() }
            Text("Volume: ${(s.volume * 100).roundToInt()}%", color = Amy.TextDim, fontSize = 13.sp)
            Slider(
                value = s.volume, onValueChange = { s.volume = it; app.changed() },
                colors = SliderDefaults.colors(thumbColor = Amy.AccentHi, activeTrackColor = Amy.Accent, inactiveTrackColor = Amy.Stroke)
            )
            Spacer(Modifier.height(10.dp))
            SectionTitle("Jogo")
            Text("Velocidade do avanço rápido (segurar Espaço): ${s.ffSpeed}x", color = Amy.TextDim, fontSize = 13.sp)
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                listOf(2, 3, 4, 6, 8, 10).forEach { m -> Chip("${m}x", selected = s.ffSpeed == m) { s.ffSpeed = m; app.changed() } }
            }
            Spacer(Modifier.height(12.dp))
            ToggleRow("Voltar no tempo", "Segure R para voltar alguns segundos no jogo.", s.rewind) { s.rewind = it; app.changed() }
            ToggleRow("Pausar ao trocar de janela", "Pausa o jogo quando você clica em outro programa.", s.pauseOnFocusLoss) {
                s.pauseOnFocusLoss = it; app.changed()
            }
            Spacer(Modifier.height(10.dp))
            Row(verticalAlignment = Alignment.CenterVertically) {
                SectionTitle("Teclado")
                Spacer(Modifier.weight(1f))
                Text("Restaurar padrão", color = Amy.AccentHi, fontSize = 12.sp, fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.clip(RoundedCornerShape(8.dp)).clickable { app.capturing = null; app.resetKeys() }
                        .padding(horizontal = 8.dp, vertical = 4.dp))
            }
            Text("Clique numa ação e aperte a tecla nova. Esc cancela.", color = Amy.TextMute, fontSize = 12.sp)
            Spacer(Modifier.height(8.dp))
            Bindings.actions.forEach { a -> KeyRow(a.label, Bindings.keyName(s.keys[a.id]), app.capturing == a.id) {
                app.capturing = if (app.capturing == a.id) null else a.id
            } }
            Spacer(Modifier.height(8.dp))
            Text(
                "Teclas fixas: Esc ou P pausa, F5 salva o estado, F8 carrega, F6/F7 trocam o espaço, F2 reinicia, F11 ou Alt+Enter deixa em tela cheia.",
                color = Amy.TextMute, fontSize = 12.sp, lineHeight = 17.sp
            )
            Text(
                "Controle de Xbox: direcional ou analógico, B = A, A = B, Start, Back = Select, LB/RB = L/R, RT acelera, LT volta no tempo, Y/X = turbo.",
                color = Amy.TextMute, fontSize = 12.sp, lineHeight = 17.sp, modifier = Modifier.padding(top = 4.dp)
            )
            Spacer(Modifier.height(14.dp))
            SectionTitle("Pastas")
            Text("Saves e estados ficam em: ${AppDirs.root.absolutePath}", color = Amy.TextMute, fontSize = 12.sp)
        }
    }
}

@Composable
private fun KeyRow(label: String, keyName: String, waiting: Boolean, onClick: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().padding(vertical = 3.dp).clip(RoundedCornerShape(10.dp))
            .background(if (waiting) Amy.AccentDeep else Amy.Surface)
            .border(1.dp, if (waiting) Amy.Accent else Amy.Stroke, RoundedCornerShape(10.dp))
            .clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 9.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = Amy.Text, fontSize = 14.sp, modifier = Modifier.weight(1f))
        Text(if (waiting) "Aperte uma tecla…" else keyName, color = if (waiting) Color.White else Amy.AccentHi,
            fontSize = 13.sp, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun SectionTitle(text: String) {
    Text(text.uppercase(), color = Amy.Accent, fontSize = 11.sp, fontWeight = FontWeight.Bold, letterSpacing = 1.5.sp)
    Spacer(Modifier.height(8.dp))
}

@Composable
private fun ToggleRow(title: String, subtitle: String?, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().clickable { onChange(!checked) }.padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title, color = Amy.Text, fontSize = 14.sp)
            if (subtitle != null) Text(subtitle, color = Amy.TextMute, fontSize = 12.sp)
        }
        Switch(
            checked = checked, onCheckedChange = onChange,
            colors = SwitchDefaults.colors(checkedTrackColor = Amy.Accent, checkedThumbColor = Color.White, uncheckedTrackColor = Amy.Surface)
        )
    }
}

// ---------------------------------------------------------------- Peças

@Composable
fun AmyButton(text: String, icon: ImageVector?, primary: Boolean = false, onClick: () -> Unit) {
    val hover = remember { MutableInteractionSource() }
    val hovered by hover.collectIsHoveredAsState()
    val bg = when {
        primary && hovered -> Amy.AccentHi
        primary -> Amy.Accent
        hovered -> Amy.SurfaceHi
        else -> Amy.Surface
    }
    Row(
        Modifier.clip(RoundedCornerShape(12.dp)).background(bg)
            .border(1.dp, if (primary) Color.Transparent else Amy.Stroke, RoundedCornerShape(12.dp))
            .hoverable(hover).clickable(onClick = onClick).padding(horizontal = 16.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        val fg = if (primary) Color.White else Amy.Text
        if (icon != null) {
            Icon(icon, null, tint = fg, modifier = Modifier.size(18.dp))
            Spacer(Modifier.width(8.dp))
        }
        Text(text, color = fg, fontSize = 14.sp, fontWeight = FontWeight.SemiBold)
    }
}

@OptIn(androidx.compose.foundation.ExperimentalFoundationApi::class)
@Composable
fun IconPill(icon: ImageVector, label: String, onClick: () -> Unit) {
    val hover = remember { MutableInteractionSource() }
    val hovered by hover.collectIsHoveredAsState()
    androidx.compose.foundation.TooltipArea(
        tooltip = {
            Text(label, color = Amy.Text, fontSize = 12.sp,
                modifier = Modifier.clip(RoundedCornerShape(6.dp)).background(Amy.SurfaceHi).padding(horizontal = 8.dp, vertical = 4.dp))
        },
        delayMillis = 400
    ) {
        Box(
            Modifier.size(40.dp).clip(RoundedCornerShape(12.dp))
                .background(if (hovered) Amy.SurfaceHi else Amy.Surface.copy(alpha = 0.85f))
                .border(1.dp, Amy.Stroke, RoundedCornerShape(12.dp))
                .hoverable(hover).clickable(onClick = onClick),
            contentAlignment = Alignment.Center
        ) {
            Icon(icon, label, tint = Amy.Text, modifier = Modifier.size(20.dp))
        }
    }
}

@Composable
private fun MenuItem(text: String, icon: ImageVector, key: String?, primary: Boolean = false, onClick: () -> Unit) {
    val hover = remember { MutableInteractionSource() }
    val hovered by hover.collectIsHoveredAsState()
    Row(
        Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp))
            .background(if (primary) (if (hovered) Amy.AccentHi else Amy.Accent) else if (hovered) Amy.SurfaceHi else Amy.Surface)
            .hoverable(hover).clickable(onClick = onClick).padding(horizontal = 14.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Icon(icon, null, tint = if (primary) Color.White else Amy.AccentHi, modifier = Modifier.size(18.dp))
        Spacer(Modifier.width(12.dp))
        Text(text, color = if (primary) Color.White else Amy.Text, fontSize = 14.sp, modifier = Modifier.weight(1f))
        if (key != null) Text(key, color = if (primary) Color.White.copy(alpha = 0.8f) else Amy.TextMute, fontSize = 12.sp)
    }
}

@Composable
private fun Chip(text: String, selected: Boolean, onClick: () -> Unit) {
    Box(
        Modifier.clip(RoundedCornerShape(10.dp))
            .background(if (selected) Amy.Accent else Amy.Surface)
            .border(1.dp, if (selected) Amy.Accent else Amy.Stroke, RoundedCornerShape(10.dp))
            .clickable(onClick = onClick).padding(horizontal = 11.dp, vertical = 7.dp)
    ) {
        Text(text, color = if (selected) Color.White else Amy.TextDim, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun SystemBadge(system: String) {
    val c = Amy.sysColor(system)
    Box(Modifier.clip(RoundedCornerShape(6.dp)).background(c.copy(alpha = 0.18f)).padding(horizontal = 7.dp, vertical = 3.dp)) {
        Text(Amy.sysShort(system), color = c, fontSize = 11.sp, fontWeight = FontWeight.Bold)
    }
}

/** A gema do Amethyst desenhada (hexágono facetado). */
@Composable
fun GemMark(modifier: Modifier) {
    Canvas(modifier) {
        val w = size.width
        val h = size.height
        fun p(x: Float, y: Float) = androidx.compose.ui.geometry.Offset(w * x, h * y)
        val outline = androidx.compose.ui.graphics.Path().apply {
            moveTo(w * 0.5f, 0f); lineTo(w * 0.93f, h * 0.25f); lineTo(w * 0.93f, h * 0.75f)
            lineTo(w * 0.5f, h); lineTo(w * 0.07f, h * 0.75f); lineTo(w * 0.07f, h * 0.25f); close()
        }
        drawPath(outline, Brush.linearGradient(listOf(Amy.AccentHi, Amy.Accent, Amy.AccentDeep), p(0.2f, 0f), p(0.8f, 1f)))
        val top = androidx.compose.ui.graphics.Path().apply {
            moveTo(w * 0.5f, h * 0.18f); lineTo(w * 0.78f, h * 0.34f); lineTo(w * 0.5f, h * 0.5f); lineTo(w * 0.22f, h * 0.34f); close()
        }
        drawPath(top, Color.White.copy(alpha = 0.35f))
        drawLine(Color.White.copy(alpha = 0.25f), p(0.5f, 0.5f), p(0.5f, 0.92f), strokeWidth = w * 0.03f)
    }
}

@Composable
fun ToastHost(app: AppState) {
    val t = app.toast
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(t) {
        if (t != null) {
            visible = true
            delay(2200)
            visible = false
        }
    }
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.BottomCenter) {
        AnimatedVisibility(visible && t != null, enter = fadeIn(), exit = fadeOut()) {
            Text(
                t?.first ?: "",
                color = Amy.Text, fontSize = 14.sp,
                modifier = Modifier.padding(bottom = 40.dp).clip(RoundedCornerShape(12.dp)).background(Amy.SurfaceHi)
                    .border(1.dp, Amy.Stroke, RoundedCornerShape(12.dp)).padding(horizontal = 18.dp, vertical = 10.dp)
            )
        }
    }
}
