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
import com.irinelstudio.amethyst.Amy
import com.irinelstudio.amethyst.AmethystHomeScreen
import com.irinelstudio.amethyst.AmyToast
import com.irinelstudio.amethyst.ProfileModal
import com.irinelstudio.amethyst.DesktopSettingsModal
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

/** Biblioteca, hub e perfil: as mesmas telas do app de Android (ui/HomeScreens.kt). */
@Composable
fun HomeScreen(app: AppState, toggleFullscreen: () -> Unit) {
    PhoneScale { HomeContent(app, toggleFullscreen) }
}

/**
 * As telas vieram do celular (paisagem, ~400 dp de altura). No PC a janela é bem mais alta,
 * então tudo é ampliado na mesma proporção para manter o desenho do celular na tela cheia.
 */
@Composable
fun PhoneScale(content: @Composable () -> Unit) {
    androidx.compose.foundation.layout.BoxWithConstraints(Modifier.fillMaxSize()) {
        val k = (minOf(maxHeight.value / 500f, maxWidth.value / 900f)).coerceIn(1f, 2.2f)
        val base = androidx.compose.ui.platform.LocalDensity.current
        androidx.compose.runtime.CompositionLocalProvider(
            androidx.compose.ui.platform.LocalDensity provides androidx.compose.ui.unit.Density(base.density * k, base.fontScale)
        ) { content() }
    }
}

@Composable
private fun HomeContent(app: AppState, toggleFullscreen: () -> Unit) {
    Box(Modifier.fillMaxSize()) {
        AmethystHomeScreen(
            games = app.games,
            profile = app.profile,
            quickResumeHub = true,
            storage = app.storage,
            hubMode = app.hubMode,
            sysFilter = app.sysFilter,
            gridView = app.gridView,
            selectedGameId = app.selectedGameId,
            onOpenHub = { app.hubMode = true },
            onSelectConsole = { sys -> app.sysFilter = sys; app.hubMode = false },
            onToggleGrid = { app.gridView = !app.gridView },
            onOpenSettings = { app.showSettings = true },
            onOpenProfile = { app.showProfile = true },
            onSelectGame = { app.selectedGameId = it.id },
            onLaunchGame = { app.launch(it) },
            onToggleFav = { app.toggleFav(it) },
            onRefreshMeta = { app.refreshMeta(it) },
            onDeleteGame = { app.removeGame(it) }
        )
        AnimatedVisibility(app.showProfile, enter = fadeIn(), exit = fadeOut()) {
            ProfileModal(
                profile = app.profile,
                games = app.games,
                storage = app.storage,
                onUpdateProfile = { np -> app.profile = np; app.storage.saveProfile(np) },
                onPickPhoto = {
                    chooseImageFile()?.let { f ->
                        app.storage.importPhoto(f)?.let { path ->
                            val np = app.profile.copy(photoPath = path)
                            app.profile = np
                            app.storage.saveProfile(np)
                        }
                    }
                },
                onExportPng = { _, _, _, _ -> app.showToast("A imagem do Cartão do Jogador chega numa próxima versão do PC") },
                onExportBackup = {
                    val stamp = java.text.SimpleDateFormat("yyyyMMdd-HHmm", java.util.Locale.US).format(java.util.Date())
                    chooseSaveFile("Amethyst-Saves-$stamp.zip")?.let { f ->
                        app.showToast(if (app.storage.exportBackup(f)) "Backup exportado: ${f.name}" else "Erro ao exportar o backup")
                    }
                },
                onImportBackup = {
                    chooseZipFile()?.let { f ->
                        app.showToast(if (app.storage.restoreZip(f)) "Saves restaurados do backup" else "Erro ao restaurar o backup")
                    }
                },
                onToast = { app.showToast(it) },
                onOpenRecordings = { app.showToast("A gravação de vídeo chega numa próxima versão do PC") },
                onClose = { app.showProfile = false }
            )
        }
        AnimatedVisibility(app.showSettings, enter = fadeIn(), exit = fadeOut()) {
            DesktopSettingsModal(app, inGame = false, fpsText = "", toggleFullscreen = toggleFullscreen) { app.capturing = null; app.showSettings = false }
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
    var fpsText by remember { mutableStateOf("") }
    var lastFps by remember { mutableStateOf("") }

    // Laço da tela: copia o quadro novo do emulador e redesenha.
    LaunchedEffect(Unit) {
        val buf = ByteArray(960 * 640 * 4)
        var bitmap: Bitmap? = null
        var frames = 0L
        // Medição: quadros desenhados, quadros emulados e o pior intervalo entre quadros, a cada segundo.
        // Com a variável de ambiente AMETHYST_PERF=1, também grava em %APPDATA%\Amethyst\perf.log.
        val perfLog = if (System.getenv("AMETHYST_PERF") != null) java.io.File(AppDirs.root, "perf.log") else null
        var secStart = System.nanoTime()
        var lastNs = secStart
        var uiFrames = 0
        var emuFrames = 0
        var worstMs = 0.0
        while (true) {
            withFrameNanos { }
            frames++
            val now = System.currentTimeMillis()
            val tNow = System.nanoTime()
            worstMs = maxOf(worstMs, (tNow - lastNs) / 1e6)
            lastNs = tNow
            uiFrames++
            emuFrames += NativeCore.consumeFrameDelta()
            if (tNow - secStart >= 1_000_000_000L) {
                if (settings.showFps) fpsText = "$emuFrames FPS"
                lastFps = "$emuFrames FPS"
                perfLog?.appendText("${java.time.LocalTime.now()} tela=$uiFrames emulador=$emuFrames pior_intervalo_ms=${"%.1f".format(worstMs)}\n")
                secStart = tNow
                uiFrames = 0
                emuFrames = 0
                worstMs = 0.0
            }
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

        if (settings.showFps && fpsText.isNotEmpty() && !app.paused) {
            Text(fpsText, color = Amy.Success, fontSize = 13.sp, fontWeight = FontWeight.Bold,
                modifier = Modifier.align(Alignment.BottomEnd).padding(12.dp).clip(RoundedCornerShape(6.dp))
                    .background(Color(0x99000000)).padding(horizontal = 8.dp, vertical = 3.dp))
        }
        AnimatedVisibility(barVisible && !app.paused, enter = fadeIn(), exit = fadeOut(), modifier = Modifier.align(Alignment.TopCenter)) {
            GameTopBar(app, toggleFullscreen, onSettings = { app.pause(true) })
        }

        // Pausa = o mesmo menu de Ajustes do celular, aberto na aba "Jogo".
        AnimatedVisibility(app.paused, enter = fadeIn(), exit = fadeOut()) {
            PhoneScale {
                DesktopSettingsModal(app, inGame = true, fpsText = lastFps, toggleFullscreen = toggleFullscreen) {
                    app.capturing = null
                    app.pause(false)
                }
            }
        }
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

// ---------------------------------------------------------------- Configurações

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
fun ToastHost(app: AppState, modifier: Modifier) {
    val t = app.toast
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(app.toastSeq) {
        if (t != null) {
            visible = true
            delay(2600)
            visible = false
        }
    }
    AmyToast(message = t?.first ?: "", visible = visible, seq = app.toastSeq, durationMs = 2600, modifier = modifier.padding(top = 14.dp))
}
