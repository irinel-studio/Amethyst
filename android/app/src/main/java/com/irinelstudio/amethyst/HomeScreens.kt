package com.irinelstudio.amethyst

import android.annotation.SuppressLint
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.LruCache
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.snapping.rememberSnapFlingBehavior
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.State
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.io.File
import java.util.Locale
import kotlin.math.abs
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private object CoverBmpCache {
    val lru = LruCache<String, ImageBitmap>(36)
}

private suspend fun loadCoverBitmap(path: String): ImageBitmap? {
    CoverBmpCache.lru.get(path)?.let { return it }
    return withContext(Dispatchers.IO) {
        try {
            val f = File(path)
            if (f.exists()) {
                val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                BitmapFactory.decodeFile(path, bounds)
                var sample = 1
                val maxDim = 512
                while (bounds.outWidth / sample > maxDim || bounds.outHeight / sample > maxDim) {
                    sample *= 2
                }
                val opts = BitmapFactory.Options().apply {
                    inSampleSize = sample
                    inPreferredConfig = Bitmap.Config.ARGB_8888
                }
                BitmapFactory.decodeFile(path, opts)?.asImageBitmap()?.also {
                    CoverBmpCache.lru.put(path, it)
                }
            } else null
        } catch (_: Exception) {
            null
        }
    }
}

// produceState atribui value dentro de loadCoverBitmap; o lint não segue essa chamada e acusa falso positivo.
@SuppressLint("ProduceStateDoesNotAssignValue")
@Composable
fun rememberDiskBitmap(path: String): ImageBitmap? {
    val cached = remember(path) { if (path.isEmpty()) null else CoverBmpCache.lru.get(path) }
    val state by produceState(initialValue = cached, key1 = path) {
        value = if (path.isEmpty()) null else loadCoverBitmap(path)
    }
    return state
}

@Composable
fun AmethystHomeScreen(
    games: List<GameMeta>,
    profile: ProfileData,
    settings: AppSettings,
    storage: AmethystStorage,
    hubMode: Boolean,
    sysFilter: String,
    gridView: Boolean,
    selectedGameId: String?,
    onOpenHub: () -> Unit,
    onSelectConsole: (String) -> Unit,
    onToggleGrid: () -> Unit,
    onOpenSettings: () -> Unit,
    onOpenProfile: () -> Unit,
    onSelectGame: (GameMeta) -> Unit,
    onLaunchGame: (GameMeta) -> Unit,
    onToggleFav: (GameMeta) -> Unit,
    onRefreshMeta: (GameMeta) -> Unit,
    onDeleteGame: (GameMeta) -> Unit
) {
    var search by remember { mutableStateOf("") }
    var favOnly by remember { mutableStateOf(false) }
    var saveOnly by remember { mutableStateOf(false) }
    var sortMode by remember { mutableIntStateOf(0) } // 0=Recentes, 1=A-Z, 2=Mais jogados, 3=Nota
    var confirmDeleteId by remember { mutableStateOf<String?>(null) }
    var saveRefresh by remember { mutableIntStateOf(0) }

    val filtered = remember(games, sysFilter, favOnly, saveOnly, search, sortMode, saveRefresh) {
        var l = if (sysFilter == "*") games else games.filter { it.sys == sysFilter }
        if (favOnly) l = l.filter { it.fav }
        if (saveOnly) l = l.filter { storage.hasSram(it.sramKey) }
        if (search.isNotBlank()) {
            val q = search.trim().lowercase()
            l = l.filter { it.title.lowercase().contains(q) }
        }
        when (sortMode) {
            1 -> l.sortedBy { it.title.lowercase() }
            2 -> l.sortedByDescending { it.playedMs }
            3 -> l.sortedByDescending { it.rating.toFloatOrNull() ?: 0f }
            else -> l.sortedByDescending { it.date }
        }
    }

    val activeGame = filtered.firstOrNull { it.id == selectedGameId } ?: filtered.firstOrNull()
    val lastGame = remember(games) { games.maxByOrNull { it.date } }
    val backdropPath = if (hubMode) (lastGame?.coverPath ?: "") else (activeGame?.coverPath ?: "")
    val backdrop = rememberDiskBitmap(backdropPath)
    val level = remember(games) { playerLevel(games) }

    Row(
        modifier = Modifier
            .fillMaxSize()
            .background(Amy.Bg)
    ) {
        NavRail(
            selected = if (hubMode) 0 else 1,
            profile = profile,
            level = level,
            onHome = onOpenHub,
            onLibrary = { onSelectConsole("*") },
            onProfile = onOpenProfile,
            onSettings = onOpenSettings
        )

        Box(
            modifier = Modifier
                .weight(1f)
                .fillMaxHeight()
        ) {
            // Fundo ambiente com a capa do jogo em foco (alpha nativo do Image, sem FBO na GPU Mali)
            if (backdrop != null) {
                Image(
                    bitmap = backdrop,
                    contentDescription = null,
                    contentScale = ContentScale.Crop,
                    alpha = 0.18f,
                    modifier = Modifier.fillMaxSize()
                )
            }
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Brush.horizontalGradient(listOf(Amy.Bg, Color(0xE60B0713).t(), Color(0xB30B0713).t())))
            )
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Brush.radialGradient(listOf(Color(0x2E7B4BE0).t(), Color.Transparent), center = Offset(1400f, -200f), radius = 1100f))
            )

            AnimatedContent(
                targetState = hubMode,
                transitionSpec = {
                    val dir = if (targetState) -1 else 1
                    (slideInHorizontally(tween(320, easing = FastOutSlowInEasing)) { dir * it / 8 } + fadeIn(tween(260))) togetherWith
                        (slideOutHorizontally(tween(240)) { -dir * it / 10 } + fadeOut(tween(160)))
                },
                label = "hubSwitch",
                modifier = Modifier.fillMaxSize()
            ) { isHub ->
                if (isHub) {
                    DashboardView(
                        games = games,
                        profile = profile,
                        lastGame = if (settings.quickResumeHub) lastGame else null,
                        onSelectConsole = onSelectConsole,
                        onLaunch = onLaunchGame,
                        onOpenGame = { g ->
                            onSelectConsole("*")
                            onSelectGame(g)
                        },
                        onOpenSettings = onOpenSettings
                    )
                } else {
                    Column(
                        modifier = Modifier
                            .fillMaxSize()
                            .padding(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 10.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        // Barra da biblioteca: filtros de console, busca, favoritos, saves, ordem e modo de exibição
                        val sortNames = listOf("Recentes", "A–Z", "Mais jogados", "Nota")
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text("Biblioteca", color = Amy.Text, fontSize = 18.sp, fontWeight = FontWeight.ExtraBold, maxLines = 1)
                            Row(
                                modifier = Modifier
                                    .weight(1f)
                                    .horizontalScroll(rememberScrollState()),
                                horizontalArrangement = Arrangement.spacedBy(6.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                FilterChipAmy("Todos", games.size, sysFilter == "*", Amy.Accent) { onSelectConsole("*") }
                                listOf("snes", "sms", "gg", "sg", "gba", "gbc", "gb").forEach { s ->
                                    val c = games.count { it.sys == s }
                                    if (c > 0 || sysFilter == s) {
                                        FilterChipAmy(Amy.sysShort(s), c, sysFilter == s, Amy.sysColor(s)) { onSelectConsole(s) }
                                    }
                                }
                            }
                            if (games.isNotEmpty()) {
                                Row(
                                    modifier = Modifier
                                        .width(150.dp)
                                        .height(34.dp)
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(Amy.Surface)
                                        .border(1.dp, if (search.isNotEmpty()) Amy.Accent.copy(alpha = 0.6f) else Amy.StrokeSoft, RoundedCornerShape(10.dp))
                                        .padding(horizontal = 10.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(7.dp)
                                ) {
                                    AmyGlyph(Glyph.Search, Amy.TextMute, Modifier.size(13.dp))
                                    Box(modifier = Modifier.weight(1f)) {
                                        if (search.isEmpty()) {
                                            Text("Buscar", color = Amy.TextMute, fontSize = 12.sp)
                                        }
                                        BasicTextField(
                                            value = search,
                                            onValueChange = { search = it },
                                            singleLine = true,
                                            textStyle = TextStyle(color = Amy.Text, fontSize = 12.sp, fontWeight = FontWeight.SemiBold),
                                            cursorBrush = SolidColor(Amy.AccentHi),
                                            modifier = Modifier.fillMaxWidth()
                                        )
                                    }
                                }
                                AmyIconToggle(Glyph.Star, favOnly, Amy.Gold) { favOnly = !favOnly }
                                AmyIconToggle(Glyph.Save, saveOnly, Amy.Success) { saveOnly = !saveOnly }
                                AmyButton(sortNames[sortMode], kind = AmyButtonKind.Ghost, glyph = Glyph.Sort, compact = true) {
                                    sortMode = (sortMode + 1) % 4
                                }
                                AmyIconToggle(if (gridView) Glyph.Carousel else Glyph.Grid, false) { onToggleGrid() }
                            }
                        }

                        if (activeGame == null) {
                            EmptyLibrary(
                                hasGames = games.isNotEmpty(),
                                modifier = Modifier.weight(1f).fillMaxWidth(),
                                onOpenSettings = onOpenSettings
                            )
                        } else {
                            Row(
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(14.dp)
                            ) {
                                AnimatedContent(
                                    targetState = activeGame,
                                    contentKey = { it.id },
                                    transitionSpec = {
                                        (fadeIn(tween(240)) + slideInVertically(tween(280, easing = FastOutSlowInEasing)) { it / 16 }) togetherWith fadeOut(tween(140))
                                    },
                                    label = "detail",
                                    modifier = Modifier
                                        .weight(0.38f)
                                        .fillMaxHeight()
                                ) { g ->
                                    GameDetailPanel(
                                        game = g,
                                        storage = storage,
                                        saveRefresh = saveRefresh,
                                        asking = confirmDeleteId == g.id,
                                        onLaunch = { onLaunchGame(g) },
                                        onToggleFav = { onToggleFav(g) },
                                        onRefreshMeta = { onRefreshMeta(g) },
                                        onClearSave = {
                                            storage.deleteSram(g.sramKey)
                                            saveRefresh++
                                        },
                                        onDelete = {
                                            if (confirmDeleteId == g.id) {
                                                confirmDeleteId = null
                                                onDeleteGame(g)
                                            } else {
                                                confirmDeleteId = g.id
                                            }
                                        }
                                    )
                                }

                                AnimatedContent(
                                    targetState = gridView,
                                    transitionSpec = { (fadeIn(tween(240)) + scaleIn(tween(260), initialScale = 0.97f)) togetherWith fadeOut(tween(140)) },
                                    label = "gridSwitch",
                                    modifier = Modifier
                                        .weight(0.62f)
                                        .fillMaxHeight()
                                ) { isGrid ->
                                    if (isGrid) {
                                        LazyVerticalGrid(
                                            columns = GridCells.Adaptive(100.dp),
                                            modifier = Modifier.fillMaxSize(),
                                            contentPadding = PaddingValues(top = 4.dp, bottom = 8.dp, start = 2.dp, end = 2.dp),
                                            horizontalArrangement = Arrangement.spacedBy(10.dp),
                                            verticalArrangement = Arrangement.spacedBy(12.dp)
                                        ) {
                                            items(filtered, key = { it.id }) { g ->
                                                GameTile(g, g.id == activeGame.id, Modifier.animateItem()) {
                                                    if (g.id == activeGame.id) onLaunchGame(g) else onSelectGame(g)
                                                }
                                            }
                                        }
                                    } else {
                                        GameCarousel(
                                            games = filtered,
                                            activeId = activeGame.id,
                                            onSelect = onSelectGame,
                                            onLaunch = onLaunchGame
                                        )
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun NavRail(
    selected: Int,
    profile: ProfileData,
    level: Int,
    onHome: () -> Unit,
    onLibrary: () -> Unit,
    onProfile: () -> Unit,
    onSettings: () -> Unit
) {
    val photo = rememberDiskBitmap(profile.photoPath)
    Column(
        modifier = Modifier
            .fillMaxHeight()
            .width(76.dp)
            .background(Amy.Panel)
            .drawBehind {
                drawLine(Amy.Stroke, Offset(size.width - 0.5f, 0f), Offset(size.width - 0.5f, size.height), 1f)
            }
            .padding(vertical = 12.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        AmethystGemIcon(Modifier.size(28.dp))
        Spacer(Modifier.height(14.dp))
        Column(
            modifier = Modifier
                .weight(1f)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(4.dp),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            RailItem(Glyph.Home, "Início", selected == 0, onHome)
            RailItem(Glyph.Library, "Jogos", selected == 1, onLibrary)
            RailItem(Glyph.Settings, "Ajustes", false, onSettings)
        }
        // Avatar com nível: abre o Cartão do Jogador
        Box(
            modifier = Modifier
                .amyClick(onClick = onProfile)
                .size(44.dp),
            contentAlignment = Alignment.Center
        ) {
            Box(
                modifier = Modifier
                    .size(38.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .background(Amy.SurfaceHi)
                    .border(1.5.dp, Brush.linearGradient(listOf(Amy.GoldHi, Amy.Accent)), RoundedCornerShape(12.dp)),
                contentAlignment = Alignment.Center
            ) {
                if (photo != null) {
                    Image(photo, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                } else {
                    PixelAvatarCanvas(profile.av, Modifier.fillMaxSize())
                }
            }
            Text(
                "$level",
                color = Amy.Bg,
                fontSize = 8.sp,
                fontWeight = FontWeight.Black,
                fontFamily = FontFamily.Monospace,
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .background(Amy.Gold, RoundedCornerShape(5.dp))
                    .padding(horizontal = 3.dp)
            )
        }
    }
}

@Composable
private fun RailItem(glyph: Glyph, label: String, selected: Boolean, onClick: () -> Unit) {
    val bg by animateColorAsState(if (selected) Amy.Accent.copy(alpha = 0.18f) else Color.Transparent, tween(220), label = "railBg")
    val fg by animateColorAsState(if (selected) Amy.AccentHi else Amy.TextMute, tween(220), label = "railFg")
    val barH by animateDpAsState(if (selected) 22.dp else 0.dp, spring(dampingRatio = 0.6f, stiffness = 500f), label = "railBar")
    Box(
        modifier = Modifier
            .width(76.dp)
            .height(54.dp)
    ) {
        Box(
            modifier = Modifier
                .align(Alignment.CenterStart)
                .width(3.dp)
                .height(barH)
                .clip(RoundedCornerShape(topEnd = 3.dp, bottomEnd = 3.dp))
                .background(Amy.Accent)
        )
        Column(
            modifier = Modifier
                .align(Alignment.Center)
                .amyClick(onClick = onClick)
                .clip(RoundedCornerShape(14.dp))
                .background(bg)
                .padding(horizontal = 10.dp, vertical = 7.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(3.dp)
        ) {
            AmyGlyph(glyph, fg, Modifier.size(19.dp))
            Text(label, color = fg, fontSize = 9.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
        }
    }
}

@Composable
private fun DashboardView(
    games: List<GameMeta>,
    profile: ProfileData,
    lastGame: GameMeta?,
    onSelectConsole: (String) -> Unit,
    onLaunch: (GameMeta) -> Unit,
    onOpenGame: (GameMeta) -> Unit,
    onOpenSettings: () -> Unit
) {
    val recent = remember(games) { games.sortedByDescending { it.date }.take(14) }
    val totalMs = remember(games) { games.sumOf { it.playedMs } }
    val greeting = remember {
        when (java.util.Calendar.getInstance().get(java.util.Calendar.HOUR_OF_DAY)) {
            in 5..11 -> "Bom dia"
            in 12..17 -> "Boa tarde"
            else -> "Boa noite"
        }
    }

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val showRecents = maxHeight >= 300.dp && recent.size > 1
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(start = 20.dp, end = 20.dp, top = 14.dp, bottom = 12.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .amyEnter(0),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    AmyLabel(greeting, Amy.AccentHi)
                    Text(
                        profile.name,
                        color = Amy.Text,
                        fontSize = 22.sp,
                        fontWeight = FontWeight.ExtraBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                HeaderStat("${games.size}", if (games.size == 1) "jogo" else "jogos")
                HeaderStat(formatPlaytime(totalMs), "jogado")
            }

            Row(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                ResumeHero(
                    game = lastGame,
                    totalGames = games.size,
                    modifier = Modifier
                        .weight(1.35f)
                        .fillMaxHeight()
                        .amyEnter(1),
                    onLaunch = onLaunch,
                    onOpenLibrary = { onSelectConsole("*") },
                    onOpenSettings = onOpenSettings
                )
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxHeight(),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    // Master System e Game Gear só aparecem no painel quando a biblioteca tem jogos deles.
                    listOf("snes", "sms", "gg", "sg", "gba", "gbc", "gb").filter { it != "sms" && it != "gg" && it != "sg" || games.any { g -> g.sys == it } }.forEachIndexed { i, s ->
                        val list = games.filter { it.sys == s }
                        ConsoleTile(
                            sys = s,
                            count = list.size,
                            playedMs = list.sumOf { it.playedMs },
                            modifier = Modifier
                                .weight(1f)
                                .fillMaxWidth()
                                .amyEnter(2 + i)
                        ) { onSelectConsole(s) }
                    }
                }
            }

            if (showRecents) {
                Column(
                    modifier = Modifier.amyEnter(5),
                    verticalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    AmyLabel("Jogados recentemente")
                    LazyRow(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(62.dp),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        items(recent, key = { it.id }) { g ->
                            val bmp = rememberDiskBitmap(g.coverPath)
                            Box(
                                modifier = Modifier
                                    .amyClick(pressedScale = 0.92f) { onOpenGame(g) }
                                    .size(62.dp)
                                    .clip(RoundedCornerShape(12.dp))
                                    .background(Amy.Surface)
                                    .border(1.dp, Amy.sysColor(g.sys).copy(alpha = 0.35f), RoundedCornerShape(12.dp))
                            ) {
                                if (bmp != null) {
                                    Image(bmp, g.title, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                                } else {
                                    CoverPlaceholder(g, Modifier.fillMaxSize(), small = true)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun HeaderStat(value: String, label: String) {
    Column(
        modifier = Modifier
            .clip(RoundedCornerShape(12.dp))
            .background(Amy.Surface.copy(alpha = 0.8f))
            .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(12.dp))
            .padding(horizontal = 12.dp, vertical = 6.dp),
        horizontalAlignment = Alignment.End
    ) {
        Text(value, color = Amy.Text, fontSize = 14.sp, fontWeight = FontWeight.ExtraBold, fontFamily = FontFamily.Monospace, maxLines = 1)
        AmyLabel(label)
    }
}

@Composable
private fun ResumeHero(
    game: GameMeta?,
    totalGames: Int,
    modifier: Modifier,
    onLaunch: (GameMeta) -> Unit,
    onOpenLibrary: () -> Unit,
    onOpenSettings: () -> Unit
) {
    val shape = RoundedCornerShape(20.dp)
    val cover = rememberDiskBitmap(game?.coverPath ?: "")
    val accent = if (game != null) Amy.sysColor(game.sys) else Amy.Accent
    val action: () -> Unit = when {
        game != null -> { { onLaunch(game) } }
        totalGames > 0 -> onOpenLibrary
        else -> onOpenSettings
    }
    Box(
        modifier = modifier
            .amyClick(pressedScale = 0.985f, onClick = action)
            .clip(shape)
            .background(Amy.Surface)
            .border(1.dp, Brush.linearGradient(listOf(accent.copy(alpha = 0.55f), Amy.Stroke, Amy.Stroke)), shape)
    ) {
        if (cover != null) {
            Image(cover, null, contentScale = ContentScale.Crop, alpha = 0.32f, modifier = Modifier.fillMaxSize())
        }
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Brush.horizontalGradient(listOf(Amy.Surface, Amy.Surface.copy(alpha = 0.9f), Amy.Surface.copy(alpha = 0.35f))))
        )
        GemFacets(Modifier.fillMaxSize(), accent)
        Row(
            modifier = Modifier
                .fillMaxSize()
                .padding(16.dp),
            horizontalArrangement = Arrangement.spacedBy(14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight(),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                when {
                    game != null -> {
                        AmyLabel("Continuar jogando", Amy.AccentHi)
                        Text(game.title, color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold, maxLines = 2, overflow = TextOverflow.Ellipsis, lineHeight = 23.sp)
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                            SysTag(game.sys)
                            Text(formatPlaytime(game.playedMs), color = Amy.TextDim, fontSize = 11.sp, fontFamily = FontFamily.Monospace)
                        }
                    }
                    totalGames > 0 -> {
                        AmyLabel("Sua coleção", Amy.AccentHi)
                        Text("$totalGames ${if (totalGames == 1) "jogo pronto" else "jogos prontos"} para jogar", color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold, maxLines = 2)
                    }
                    else -> {
                        AmyLabel("Bem-vindo ao Amethyst", Amy.AccentHi)
                        Text("Sua coleção começa aqui", color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold, maxLines = 2)
                        Text("Importe suas ROMs em Ajustes → Sistema.", color = Amy.TextDim, fontSize = 11.sp, maxLines = 2)
                    }
                }
                Spacer(Modifier.weight(1f))
                AmyButton(
                    text = when {
                        game != null -> "Jogar"
                        totalGames > 0 -> "Abrir biblioteca"
                        else -> "Adicionar ROMs"
                    },
                    kind = AmyButtonKind.Primary,
                    glyph = if (game != null) Glyph.Play else null,
                    onClick = action
                )
            }
            if (game != null) {
                Box(
                    modifier = Modifier
                        .fillMaxHeight()
                        .aspectRatio(1f)
                        .shadow(14.dp, RoundedCornerShape(16.dp), ambientColor = accent, spotColor = accent)
                        .clip(RoundedCornerShape(16.dp))
                        .background(Amy.SurfaceHi)
                        .border(1.dp, accent.copy(alpha = 0.45f), RoundedCornerShape(16.dp)),
                    contentAlignment = Alignment.Center
                ) {
                    if (cover != null) {
                        Image(cover, game.title, contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize())
                    } else {
                        CoverPlaceholder(game, Modifier.fillMaxSize())
                    }
                }
            }
        }
    }
}

/** Facetas de gema bem sutis no canto, a marca visual do Amethyst. */
@Composable
private fun GemFacets(modifier: Modifier, tint: Color) {
    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        val c = tint.copy(alpha = 0.07f)
        val sw = 1.2f
        val cx = w * 0.98f
        val cy = h * 0.0f
        for (i in 1..5) {
            val r = h * 0.28f * i
            val p = Path().apply {
                moveTo(cx - r, cy)
                lineTo(cx - r * 0.5f, cy + r * 0.86f)
                lineTo(cx + r * 0.5f, cy + r * 0.86f)
            }
            drawPath(p, c, style = androidx.compose.ui.graphics.drawscope.Stroke(width = sw))
        }
    }
}

@Composable
private fun ConsoleTile(sys: String, count: Int, playedMs: Long, modifier: Modifier, onClick: () -> Unit) {
    val accent = Amy.sysColor(sys)
    val shape = RoundedCornerShape(16.dp)
    Row(
        modifier = modifier
            .amyClick(pressedScale = 0.97f, onClick = onClick)
            .clip(shape)
            .background(Brush.horizontalGradient(listOf(accent.copy(alpha = 0.14f), Amy.Surface, Amy.Surface)))
            .border(1.dp, accent.copy(alpha = 0.26f), shape)
            .padding(horizontal = 12.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        ConsoleIllustration(
            sys,
            Modifier
                .fillMaxHeight(0.8f)
                .aspectRatio(if (sys == "gba" || sys == "snes" || sys == "sms" || sys == "gg" || sys == "sg") 1.55f else 0.68f)
        )
        Column(modifier = Modifier.weight(1f)) {
            Text(Amy.sysName(sys), color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(
                if (count > 0) "$count ${if (count == 1) "jogo" else "jogos"} · ${formatPlaytime(playedMs)}" else "Nenhuma ROM",
                color = Amy.TextDim,
                fontSize = 10.sp,
                maxLines = 1
            )
        }
        Text("›", color = accent, fontSize = 20.sp, fontWeight = FontWeight.Light)
    }
}

@Composable
private fun ConsoleIllustration(sys: String, modifier: Modifier) {
    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        if (sys == "snes") {
            // Controle de mesa visto de cima: corpo cinza, direcional e quatro botões coloridos
            drawRoundRect(Color(0xFFC9C6D3), Offset(0f, h * 0.18f), Size(w, h * 0.64f), CornerRadius(h * 0.32f))
            drawRect(Color(0xFF231D32).t(), Offset(w * 0.15f, h * 0.38f), Size(w * 0.05f, h * 0.24f))
            drawRect(Color(0xFF231D32).t(), Offset(w * 0.105f, h * 0.475f), Size(w * 0.14f, h * 0.05f))
            drawRoundRect(Color(0xFF6C6187), Offset(w * 0.38f, h * 0.47f), Size(w * 0.09f, h * 0.06f), CornerRadius(h * 0.03f))
            drawRoundRect(Color(0xFF6C6187), Offset(w * 0.52f, h * 0.47f), Size(w * 0.09f, h * 0.06f), CornerRadius(h * 0.03f))
            val r = h * 0.07f
            drawCircle(Color(0xFF5B4FC9), r, Offset(w * 0.80f, h * 0.33f))
            drawCircle(Color(0xFF5BE3A0), r, Offset(w * 0.72f, h * 0.50f))
            drawCircle(Color(0xFFFF477E), r, Offset(w * 0.88f, h * 0.50f))
            drawCircle(Color(0xFFE8C36A), r, Offset(w * 0.80f, h * 0.67f))
        } else if (sys == "sms" || sys == "sg") {
            // Controle do Master System: corpo preto, direcional e dois botões vermelhos
            drawRoundRect(Color(0xFF1B1B22), Offset(0f, h * 0.18f), Size(w, h * 0.64f), CornerRadius(h * 0.2f))
            drawRect(Color(0xFF6C6187), Offset(w * 0.17f, h * 0.36f), Size(w * 0.05f, h * 0.28f))
            drawRect(Color(0xFF6C6187), Offset(w * 0.125f, h * 0.47f), Size(w * 0.14f, h * 0.06f))
            drawRoundRect(Color(0xFF6C6187), Offset(w * 0.40f, h * 0.30f), Size(w * 0.2f, h * 0.06f), CornerRadius(h * 0.03f))
            drawCircle(Color(0xFFFF4D4D), h * 0.1f, Offset(w * 0.76f, h * 0.52f))
            drawCircle(Color(0xFFFF4D4D), h * 0.1f, Offset(w * 0.90f, h * 0.52f))
        } else if (sys == "gg") {
            // Game Gear: portátil deitado, preto, tela larga no centro
            drawRoundRect(Color(0xFF1B1B22), Offset(0f, h * 0.1f), Size(w, h * 0.8f), CornerRadius(h * 0.3f))
            drawRoundRect(Color(0xFF3C3A4B), Offset(w * 0.24f, h * 0.2f), Size(w * 0.52f, h * 0.6f), CornerRadius(h * 0.06f))
            drawRoundRect(Color(0xFF7FE0D6), Offset(w * 0.28f, h * 0.28f), Size(w * 0.44f, h * 0.44f), CornerRadius(h * 0.03f))
            drawRect(Color(0xFF6C6187), Offset(w * 0.115f, h * 0.38f), Size(w * 0.04f, h * 0.24f))
            drawRect(Color(0xFF6C6187), Offset(w * 0.07f, h * 0.48f), Size(w * 0.13f, h * 0.05f))
            drawCircle(Color(0xFFFF4D4D), h * 0.07f, Offset(w * 0.86f, h * 0.43f))
            drawCircle(Color(0xFFFF4D4D), h * 0.07f, Offset(w * 0.80f, h * 0.58f))
        } else if (sys == "gba") {
            val body = Color(0xFF5B4FC9).t()
            drawRoundRect(body, Offset(0f, h * 0.12f), Size(w, h * 0.76f), CornerRadius(h * 0.38f))
            drawRoundRect(Color(0xFF231D32).t(), Offset(w * 0.27f, h * 0.2f), Size(w * 0.46f, h * 0.6f), CornerRadius(h * 0.06f))
            drawRoundRect(Color(0xFF8FD3FF), Offset(w * 0.31f, h * 0.27f), Size(w * 0.38f, h * 0.46f), CornerRadius(h * 0.03f))
            drawRect(Color(0xFF231D32).t(), Offset(w * 0.115f, h * 0.36f), Size(w * 0.05f, h * 0.28f))
            drawRect(Color(0xFF231D32).t(), Offset(w * 0.07f, h * 0.45f), Size(w * 0.14f, h * 0.1f))
            drawCircle(Color(0xFFFF477E), h * 0.07f, Offset(w * 0.86f, h * 0.43f))
            drawCircle(Color(0xFFFF477E), h * 0.07f, Offset(w * 0.8f, h * 0.58f))
        } else {
            val isC = sys == "gbc"
            val body = if (isC) Color(0xFF6D44B8).t() else Color(0xFFB7B4C2)
            val scr = if (isC) Color(0xFF7EE8FA) else Color(0xFF9BBC0F)
            val btn = if (isC) Color(0xFFFF477E) else Color(0xFFA62666)
            drawRoundRect(body, Offset(w * 0.06f, h * 0.03f), Size(w * 0.88f, h * 0.94f), CornerRadius(w * 0.14f))
            drawRoundRect(Color(0xFF241E33).t(), Offset(w * 0.15f, h * 0.10f), Size(w * 0.70f, h * 0.39f), CornerRadius(w * 0.07f))
            drawRoundRect(scr, Offset(w * 0.24f, h * 0.14f), Size(w * 0.52f, h * 0.27f), CornerRadius(w * 0.03f))
            drawRect(Color(0xFF231D32).t(), Offset(w * 0.23f, h * 0.60f), Size(w * 0.09f, h * 0.17f))
            drawRect(Color(0xFF231D32).t(), Offset(w * 0.16f, h * 0.65f), Size(w * 0.24f, h * 0.06f))
            drawCircle(btn, w * 0.065f, Offset(w * 0.74f, h * 0.64f))
            drawCircle(btn, w * 0.065f, Offset(w * 0.61f, h * 0.72f))
        }
    }
}

@Composable
private fun FilterChipAmy(label: String, count: Int, selected: Boolean, accent: Color, onClick: () -> Unit) {
    val bg by animateColorAsState(if (selected) accent.copy(alpha = 0.2f) else Amy.Surface, tween(200), label = "chipBg")
    val stroke by animateColorAsState(if (selected) accent.copy(alpha = 0.75f) else Amy.StrokeSoft, tween(200), label = "chipStroke")
    Row(
        modifier = Modifier
            .amyClick(onClick = onClick)
            .height(34.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(bg)
            .border(1.dp, stroke, RoundedCornerShape(10.dp))
            .padding(horizontal = 11.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = if (selected) Amy.Text else Amy.TextDim, fontSize = 11.sp, fontWeight = FontWeight.Bold, maxLines = 1)
        Text(
            "$count",
            color = if (selected) accent else Amy.TextMute,
            fontSize = 10.sp,
            fontWeight = FontWeight.ExtraBold,
            fontFamily = FontFamily.Monospace
        )
    }
}

@Composable
private fun EmptyLibrary(hasGames: Boolean, modifier: Modifier, onOpenSettings: () -> Unit) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(20.dp))
            .background(Amy.Surface.copy(alpha = 0.6f))
            .border(1.dp, Amy.Stroke, RoundedCornerShape(20.dp))
            .padding(24.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(10.dp, Alignment.CenterVertically)
    ) {
        AmethystGemIcon(Modifier.size(40.dp))
        Text(
            if (hasGames) "Nenhum jogo com esse filtro" else "Nenhum jogo aqui ainda",
            color = Amy.Text,
            fontSize = 16.sp,
            fontWeight = FontWeight.Bold
        )
        Text(
            if (hasGames) "Tente outro console, limpe a busca ou desligue os filtros." else "Adicione uma pasta de ROMs em Ajustes → Sistema.",
            color = Amy.TextDim,
            fontSize = 12.sp,
            textAlign = TextAlign.Center
        )
        if (!hasGames) {
            AmyButton("Adicionar ROMs", kind = AmyButtonKind.Primary, onClick = onOpenSettings)
        }
    }
}

@Composable
private fun GameDetailPanel(
    game: GameMeta,
    storage: AmethystStorage,
    saveRefresh: Int,
    asking: Boolean,
    onLaunch: () -> Unit,
    onToggleFav: () -> Unit,
    onRefreshMeta: () -> Unit,
    onClearSave: () -> Unit,
    onDelete: () -> Unit
) {
    val accent = Amy.sysColor(game.sys)
    val cover = rememberDiskBitmap(game.coverPath)
    val savSz = remember(game.sramKey, saveRefresh) { storage.sramSizeBytes(game.sramKey) }
    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
    val compact = maxHeight < 330.dp
    val coverH = (maxHeight * 0.26f).coerceIn(56.dp, 118.dp)
    Column(
        modifier = Modifier
            .fillMaxSize()
            .clip(RoundedCornerShape(20.dp))
            .background(Amy.Panel.copy(alpha = 0.92f))
            .border(1.dp, Amy.Stroke, RoundedCornerShape(20.dp))
            .verticalScroll(rememberScrollState())
            .padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(if (compact) 6.dp else 8.dp)
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(coverH)
                .clip(RoundedCornerShape(14.dp))
                .background(Amy.SurfaceHi),
            contentAlignment = Alignment.Center
        ) {
            if (cover != null) {
                Image(cover, null, contentScale = ContentScale.Crop, alpha = 0.3f, modifier = Modifier.fillMaxSize())
                Image(cover, game.title, contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize().padding(8.dp))
            } else {
                CoverPlaceholder(game, Modifier.fillMaxSize())
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
            SysTag(game.sys, long = true)
            if (game.rating.isNotEmpty()) {
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(6.dp))
                        .background(Amy.Gold.copy(alpha = 0.14f))
                        .padding(horizontal = 6.dp, vertical = 2.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(3.dp)
                ) {
                    AmyGlyph(Glyph.Star, Amy.Gold, Modifier.size(9.dp))
                    Text(game.rating, color = Amy.Gold, fontSize = 9.sp, fontWeight = FontWeight.ExtraBold)
                }
            }
        }
        Text(
            game.title,
            color = Amy.Text,
            fontSize = 17.sp,
            fontWeight = FontWeight.ExtraBold,
            maxLines = 2,
            lineHeight = 20.sp,
            overflow = TextOverflow.Ellipsis
        )
        if (game.desc.isNotEmpty()) {
            Text(game.desc, color = Amy.TextDim, fontSize = 11.sp, maxLines = 2, overflow = TextOverflow.Ellipsis, lineHeight = 14.sp)
            // A sinopse vem da Wikipédia (CC BY-SA): a licença pede a fonte junto do texto.
            Text("Fonte: Wikipédia (CC BY-SA)", color = Amy.TextDim.copy(alpha = 0.7f), fontSize = 9.sp)
        }
        Row(modifier = Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            if (game.year.isNotEmpty()) MetaStat("Ano", game.year)
            MetaStat("Tempo", formatPlaytime(game.playedMs))
            MetaStat("ROM", formatRomSize(game.size))
            if (savSz > 0L) MetaStat("Save", "${(savSz / 1024).coerceAtLeast(1)} KB")
        }
        AmyButton("Jogar", Modifier.fillMaxWidth(), kind = AmyButtonKind.Primary, glyph = Glyph.Play, onClick = onLaunch)
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            AmyButton(
                if (game.fav) "Favorito" else "Favoritar",
                Modifier.weight(1f),
                kind = if (game.fav) AmyButtonKind.Gold else AmyButtonKind.Secondary,
                glyph = Glyph.Star,
                compact = true,
                onClick = onToggleFav
            )
            AmyButton("Capa", Modifier.weight(1f), kind = AmyButtonKind.Secondary, glyph = Glyph.Image, compact = true, onClick = onRefreshMeta)
        }
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            if (savSz > 0L) {
                AmyButton("Limpar save", Modifier.weight(1f), kind = AmyButtonKind.Secondary, glyph = Glyph.Save, compact = true, onClick = onClearSave)
            }
            AmyButton(
                if (asking) "Confirmar?" else "Apagar",
                Modifier.weight(1f),
                kind = if (asking) AmyButtonKind.Danger else AmyButtonKind.Ghost,
                glyph = Glyph.Trash,
                compact = true,
                onClick = onDelete
            )
        }
        Spacer(Modifier.height(2.dp))
        Box(
            Modifier
                .fillMaxWidth()
                .height(2.dp)
                .clip(RoundedCornerShape(2.dp))
                .background(Brush.horizontalGradient(listOf(accent.copy(alpha = 0.6f), Color.Transparent)))
        )
    }
    }
}

/** Capa genérica com a identidade do app, para jogos sem arte baixada. */
@Composable
private fun CoverPlaceholder(game: GameMeta, modifier: Modifier, small: Boolean = false) {
    val accent = Amy.sysColor(game.sys)
    val initials = remember(game.title) {
        game.title.split(' ', '-', ':').filter { it.isNotBlank() }.take(2).joinToString("") { it.take(1).uppercase() }.ifEmpty { "?" }
    }
    Box(
        modifier = modifier.background(Brush.linearGradient(listOf(Amy.AccentDeep, Amy.Surface, accent.copy(alpha = 0.35f)))),
        contentAlignment = Alignment.Center
    ) {
        GemFacets(Modifier.fillMaxSize(), Amy.AccentHi)
        Text(
            initials,
            color = Amy.Text.copy(alpha = 0.9f),
            fontSize = if (small) 18.sp else 30.sp,
            fontWeight = FontWeight.Black,
            fontFamily = FontFamily.Monospace
        )
        if (!small) {
            Text(
                Amy.sysShort(game.sys),
                color = accent,
                fontSize = 9.sp,
                fontWeight = FontWeight.ExtraBold,
                letterSpacing = 1.2.sp,
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .padding(bottom = 8.dp)
            )
        }
    }
}

@Composable
private fun GameTile(game: GameMeta, selected: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val bmp = rememberDiskBitmap(game.coverPath)
    val scale by animateFloatAsState(if (selected) 1.04f else 1f, spring(dampingRatio = 0.6f, stiffness = 400f), label = "tileScale")
    val stroke by animateColorAsState(if (selected) Amy.AccentHi else Amy.StrokeSoft, tween(200), label = "tileStroke")
    val titleCol by animateColorAsState(if (selected) Amy.Text else Amy.TextDim, tween(200), label = "tileTitle")
    Column(
        modifier = modifier
            .graphicsLayer {
                scaleX = scale
                scaleY = scale
            }
            .amyClick(onClick = onClick),
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .aspectRatio(1f)
                .clip(RoundedCornerShape(14.dp))
                .background(Amy.Surface)
                .border(if (selected) 2.dp else 1.dp, stroke, RoundedCornerShape(14.dp))
        ) {
            if (bmp != null) {
                Image(bmp, game.title, contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize())
            } else {
                CoverPlaceholder(game, Modifier.fillMaxSize())
            }
            if (game.fav) {
                AmyGlyph(
                    Glyph.Star,
                    Amy.Gold,
                    Modifier
                        .align(Alignment.TopEnd)
                        .padding(5.dp)
                        .size(12.dp)
                )
            }
        }
        Text(
            game.title,
            color = titleCol,
            fontSize = 11.sp,
            fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.padding(horizontal = 2.dp)
        )
    }
}

/** Carrossel com a capa central em destaque; rolar até uma capa já a seleciona. */
@Composable
private fun GameCarousel(
    games: List<GameMeta>,
    activeId: String,
    onSelect: (GameMeta) -> Unit,
    onLaunch: (GameMeta) -> Unit
) {
    val listState = rememberLazyListState()
    val fling = rememberSnapFlingBehavior(listState)
    val scope = rememberCoroutineScope()
    val latestGames by rememberUpdatedState(games)
    val latestOnSelect by rememberUpdatedState(onSelect)
    val latestActive by rememberUpdatedState(activeId)

    fun centeredIndex(): Int? {
        val info = listState.layoutInfo
        val center = (info.viewportStartOffset + info.viewportEndOffset) / 2f
        return info.visibleItemsInfo.minByOrNull { abs((it.offset + it.size / 2f) - center) }?.index
    }

    // Ao abrir ou ao trocar o jogo ativo por fora, centraliza a capa certa
    LaunchedEffect(activeId, games.size) {
        val idx = games.indexOfFirst { it.id == activeId }
        if (idx >= 0 && centeredIndex() != idx) {
            if (listState.layoutInfo.visibleItemsInfo.isEmpty()) listState.scrollToItem(idx)
            else listState.animateScrollToItem(idx)
        }
    }
    // Quando a rolagem para, a capa do centro vira o jogo ativo
    LaunchedEffect(listState) {
        snapshotFlow { listState.isScrollInProgress }.collect { scrolling ->
            if (!scrolling) {
                val idx = centeredIndex()
                val g = idx?.let { latestGames.getOrNull(it) }
                if (g != null && g.id != latestActive) latestOnSelect(g)
            }
        }
    }

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val itemSize = (maxHeight - 56.dp).coerceIn(90.dp, 240.dp).coerceAtMost(maxWidth * 0.6f)
        val sidePad = ((maxWidth - itemSize) / 2).coerceAtLeast(0.dp)
        val gapPx = with(LocalDensity.current) { 14.dp.toPx() }
        LazyRow(
            state = listState,
            flingBehavior = fling,
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(horizontal = sidePad),
            horizontalArrangement = Arrangement.spacedBy(14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            itemsIndexed(games, key = { _, g -> g.id }) { idx, g ->
                val selected = g.id == activeId
                Column(
                    modifier = Modifier
                        .width(itemSize)
                        .graphicsLayer {
                            val info = listState.layoutInfo
                            val item = info.visibleItemsInfo.firstOrNull { it.index == idx }
                            val center = (info.viewportStartOffset + info.viewportEndOffset) / 2f
                            val d = if (item != null) {
                                (abs((item.offset + item.size / 2f) - center) / (item.size + gapPx)).coerceIn(0f, 1.5f)
                            } else 1.5f
                            val sc = 1f - 0.18f * d
                            scaleX = sc
                            scaleY = sc
                            alpha = 1f - 0.4f * d.coerceAtMost(1f)
                        }
                        .amyClick(pressedScale = 0.97f) {
                            if (selected) {
                                onLaunch(g)
                            } else {
                                onSelect(g)
                                scope.launch { listState.animateScrollToItem(idx) }
                            }
                        },
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    CarouselCover(g, selected, Modifier.size(itemSize))
                    Text(
                        g.title,
                        color = if (selected) Amy.Text else Amy.TextDim,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        textAlign = TextAlign.Center
                    )
                    Row(
                        modifier = Modifier.height(18.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        SysTag(g.sys)
                        if (selected) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                                AmyGlyph(Glyph.Play, Amy.AccentHi, Modifier.size(9.dp))
                                Text("Toque para jogar", color = Amy.AccentHi, fontSize = 9.sp, fontWeight = FontWeight.Bold, maxLines = 1)
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun CarouselCover(game: GameMeta, selected: Boolean, modifier: Modifier) {
    val bmp = rememberDiskBitmap(game.coverPath)
    val shape = RoundedCornerShape(20.dp)
    val stroke by animateColorAsState(if (selected) Amy.AccentHi else Amy.StrokeSoft, tween(220), label = "carStroke")
    val glow by animateDpAsState(if (selected) 20.dp else 0.dp, tween(260), label = "carGlow")
    Box(
        modifier = modifier
            .shadow(glow, shape, ambientColor = Amy.Accent, spotColor = Amy.Accent)
            .clip(shape)
            .background(Amy.Surface)
            .border(if (selected) 2.dp else 1.dp, stroke, shape)
    ) {
        if (bmp != null) {
            Image(bmp, game.title, contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize())
        } else {
            CoverPlaceholder(game, Modifier.fillMaxSize())
        }
    }
}

@Composable
fun SettingsModal(
    inGame: Boolean,
    fastForward: Boolean,
    slowMotion: Boolean,
    recording: Boolean = false,
    activeGame: GameMeta?,
    games: List<GameMeta>,
    linkActive: Boolean,
    linkGame: GameMeta?,
    activePlayer: Int,
    sessionDurationText: String,
    fpsText: Int,
    cartInfo: IntArray,
    settings: AppSettings,
    settingsSys: String = "gbc",
    onSelectSettingsSys: (String) -> Unit = {},
    storage: AmethystStorage,
    activeSlot: Int,
    onSelectSlot: (Int) -> Unit,
    onUpdateSettings: (AppSettings) -> Unit,
    onUpdateGameMeta: (GameMeta) -> Unit,
    onClose: () -> Unit,
    onSaveState: (Int) -> Unit,
    onLoadState: (Int) -> Unit,
    onRewindStep: () -> Unit,
    onScreenshot: () -> Unit,
    onExportSav: () -> Unit,
    onImportSav: () -> Unit,
    onExportBackup: () -> Unit,
    onImportBackup: () -> Unit,
    onToggleFastForward: () -> Unit,
    onToggleRecording: () -> Unit = {},
    onOpenRecordings: () -> Unit = {},
    onToggleSlowMotion: () -> Unit,
    onStartLink: (GameMeta) -> Unit,
    onStopLink: () -> Unit,
    onSwitchPlayer: () -> Unit,
    onResetP2: () -> Unit,
    onResetGame: () -> Unit,
    onExitToHome: () -> Unit,
    onEditLayout: () -> Unit,
    onPickFolder: () -> Unit,
    onPickFiles: () -> Unit,
    hasGbaBios: Boolean = false,
    onPickGbaBios: () -> Unit = {},
    onClearGbaBios: () -> Unit = {},
    onClearStates: () -> Unit,
    onResetDefaults: () -> Unit,
    mappingKeyTarget: String?,
    onStartMappingKey: (String?) -> Unit
) {
    val tabs = if (inGame) listOf("Jogo", "Controles", "Vídeo", "Áudio", "Sistema")
    else listOf("Controles", "Vídeo", "Áudio", "Sistema")
    var tab by remember(inGame) { mutableStateOf(tabs.first()) }
    var confirmResetPending by remember { mutableStateOf(false) }
    var showLinkPicker by remember { mutableStateOf(false) }
    var showLogs by remember { mutableStateOf(false) }
    var logRefresh by remember { mutableIntStateOf(0) }
    var cheatInput by remember { mutableStateOf("") }
    val clipboard = LocalClipboardManager.current
    var notesDraft by remember(activeGame?.id) { mutableStateOf(activeGame?.notes ?: "") }
    var slotRefresh by remember { mutableIntStateOf(0) }
    var cacheRefresh by remember { mutableIntStateOf(0) }
    val accentHex = Amy.Accent

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xD9050309).t())
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        val panelW = if (maxWidth > 980.dp) 940.dp else maxWidth * 0.95f
        val panelShape = RoundedCornerShape(22.dp)
        Row(
            modifier = Modifier
                .width(panelW)
                .fillMaxHeight(0.92f)
                .shadow(24.dp, panelShape, ambientColor = Amy.Accent, spotColor = Amy.Accent)
                .clip(panelShape)
                .background(Amy.Panel)
                .border(1.dp, Amy.Stroke, panelShape)
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
        ) {
            // Trilho lateral: título, perfil por console, abas e botão de sair
            Column(
                modifier = Modifier
                    .width(188.dp)
                    .fillMaxHeight()
                    .background(Amy.Bg)
                    .padding(start = 14.dp, end = 12.dp, top = 14.dp, bottom = 12.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                    AmethystGemIcon(Modifier.size(16.dp))
                    AmyLabel(if (inGame) "Pausado" else "Ajustes", Amy.AccentHi)
                }
                Text(
                    if (inGame) (activeGame?.title ?: "Jogo em execução") else "Configurações",
                    color = Amy.Text,
                    fontSize = 15.sp,
                    fontWeight = FontWeight.ExtraBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                if (inGame) {
                    Text(
                        "$sessionDurationText · $fpsText FPS",
                        color = Amy.TextDim,
                        fontSize = 10.sp,
                        fontFamily = FontFamily.Monospace
                    )
                }
                Spacer(Modifier.height(2.dp))
                AmyLabel(if (inGame) "Opções do ${Amy.sysShort(settingsSys)}" else "Opções de qual console?")
                Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    listOf("gb", "gbc", "gba", "snes", "sms", "gg", "sg").forEach { id ->
                        val sel = settingsSys == id
                        val col = Amy.sysColor(id)
                        val bg by animateColorAsState(if (sel) col.copy(alpha = 0.22f) else Amy.Surface, tween(200), label = "sysBg")
                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .amyClick(enabled = !inGame) { onSelectSettingsSys(id) }
                                .clip(RoundedCornerShape(8.dp))
                                .background(bg)
                                .border(1.dp, if (sel) col.copy(alpha = 0.8f) else Amy.StrokeSoft, RoundedCornerShape(8.dp))
                                .padding(vertical = 5.dp),
                            contentAlignment = Alignment.Center
                        ) {
                            Text(
                                Amy.sysShort(id),
                                color = if (sel) col else Amy.TextMute,
                                fontSize = 10.sp,
                                fontWeight = FontWeight.ExtraBold
                            )
                        }
                    }
                }
                Text(
                    "Cada console guarda as suas opções. Tema e biblioteca valem para todos.",
                    color = Amy.TextDim,
                    fontSize = 9.sp,
                    lineHeight = 11.sp
                )
                Spacer(Modifier.height(4.dp))
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .verticalScroll(rememberScrollState()),
                    verticalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    tabs.forEachIndexed { i, t ->
                        SettingsTabItem(i + 1, t, tab == t, accentHex) { tab = t }
                    }
                }
                AmyButton(
                    if (inGame) "Retomar" else "Fechar",
                    Modifier.fillMaxWidth(),
                    kind = if (inGame) AmyButtonKind.Primary else AmyButtonKind.Secondary,
                    glyph = if (inGame) Glyph.Play else Glyph.Close,
                    onClick = onClose
                )
            }
            Box(
                Modifier
                    .width(1.dp)
                    .fillMaxHeight()
                    .background(Amy.Stroke)
            )

            AnimatedContent(
                targetState = tab,
                transitionSpec = {
                    (fadeIn(tween(220)) + slideInVertically(tween(260, easing = FastOutSlowInEasing)) { it / 18 }) togetherWith fadeOut(tween(120))
                },
                label = "settingsTab",
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
            ) { curTab ->
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 20.dp, vertical = 16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Text(curTab, color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold)
                when (curTab) {
                    "Jogo" -> {
                        SetSectionHeader("ESTADOS SALVOS")
                        SetSectionCard {
                            Row(
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                modifier = Modifier.fillMaxWidth().padding(12.dp)
                            ) {
                                for (slot in 0..3) {
                                    val thumbPath = activeGame?.let { storage.stateThumbFile(it.sramKey, slot).takeIf { f -> f.exists() }?.absolutePath } ?: ""
                                    val thumbBmp = rememberDiskBitmap(thumbPath)
                                    val hasSt = remember(activeGame?.sramKey, slotRefresh) { activeGame?.let { storage.hasState(it.sramKey, slot) } ?: false }
                                    Column(
                                        modifier = Modifier
                                            .weight(1f)
                                            .clip(RoundedCornerShape(8.dp))
                                            .background(if (activeSlot == slot) Color(0xFF2C2640).t() else Color(0xFF13121A).t())
                                            .border(1.dp, if (activeSlot == slot) Color(0xFF9A78E6).t() else Color(0xFF2A2736).t(), RoundedCornerShape(8.dp))
                                            .clickable { onSelectSlot(slot) }
                                            .padding(6.dp),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                        verticalArrangement = Arrangement.spacedBy(4.dp)
                                    ) {
                                        Box(
                                            modifier = Modifier.fillMaxWidth().height(46.dp).clip(RoundedCornerShape(4.dp)).background(Color(0xFF0B0A10).t()),
                                            contentAlignment = Alignment.Center
                                        ) {
                                            if (thumbBmp != null) {
                                                Image(thumbBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                                            } else {
                                                Text(if (hasSt) "Salvo" else "Vazio", color = Color(0xFF7D7990).t(), fontSize = 10.sp)
                                            }
                                        }
                                        Text("Slot ${slot + 1}", color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.Medium)
                                    }
                                }
                            }
                            SetDivider()
                            Row(
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                modifier = Modifier.fillMaxWidth().padding(12.dp)
                            ) {
                                SetActionBtn("Salvar no Slot ${activeSlot + 1}", Modifier.weight(1f)) {
                                    onSaveState(activeSlot)
                                    slotRefresh++
                                }
                                SetActionBtn("Carregar Slot ${activeSlot + 1}", Modifier.weight(1f)) {
                                    onLoadState(activeSlot)
                                }
                            }
                            SetDivider()
                            SetPrefButton(
                                "Backup seguro de todos os saves (.zip)",
                                "Exporta todos os .sav, .rtc, states e perfil com SHA-256",
                                onClick = onExportBackup
                            )
                        }

                        SetSectionHeader("AÇÕES RÁPIDAS")
                        SetSectionCard {
                            SetSwitchRow("Avanço rápido", "Acelerar velocidade do jogo", fastForward) { onToggleFastForward() }
                            SetDivider()
                            SetSwitchRow("Gravar vídeo", "Grava só o jogo e o som, sem os controles da tela", recording) { onToggleRecording() }
                            SetDivider()
                            SetPrefButton("Ver gravações", "Assistir e excluir os vídeos gravados, dentro do app", onClick = onOpenRecordings)
                            SetDivider()
                            SetSwitchRow("Som ativado", "Mudo rápido para esta sessão", !settings.mute) { onUpdateSettings(settings.copy(mute = !it)) }
                            if (settings.slowMo) {
                                SetDivider()
                                SetSwitchRow("Slow Motion (0.5x)", "Reduzir velocidade pela metade", slowMotion) { onToggleSlowMotion() }
                            }
                            if (settings.rewindOn) {
                                SetDivider()
                                SetPrefButton("Voltar no tempo (Rewind)", "Retornar alguns segundos da sessão", onClick = onRewindStep)
                            }
                            SetDivider()
                            SetPrefButton("Capturar tela", "Salvar imagem PNG na galeria", onClick = onScreenshot)
                            if ((settingsSys == "gb" || settingsSys == "gbc")) {
                                SetDivider()
                                SetPrefButton("Alternar paleta DMG", "Trocar esquema de cores do Game Boy clássico", onClick = {
                                    onUpdateSettings(settings.copy(pal = (settings.pal + 1) % 5))
                                })
                            }
                        }

                        if ((settingsSys == "gb" || settingsSys == "gbc")) {
                            SetSectionHeader("LINK CABLE LOCAL (2 JOGADORES)")
                        SetSectionCard {
                            if (!linkActive) {
                                SetPrefButton(
                                    if (showLinkPicker) "Fechar lista de jogos" else "Conectar 2º jogo (Link Local)",
                                    "Abre 2 consoles ligados via cabo serial, na mesma tela",
                                    onClick = { showLinkPicker = !showLinkPicker }
                                )
                                if (showLinkPicker) {
                                    games.forEach { g2 ->
                                        SetDivider()
                                        SetPrefButton(g2.title, if (g2.sys == "gbc") "Game Boy Color" else "Game Boy") {
                                            showLinkPicker = false
                                            onStartLink(g2)
                                        }
                                    }
                                }
                            } else {
                                Text(
                                    "Link ativo: P2 = ${linkGame?.title ?: "Jogo 2"} (Controlando P${activePlayer + 1})",
                                    color = Color(0xFF4FF08A),
                                    fontSize = 12.sp,
                                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp)
                                )
                                SetDivider()
                                SetPrefButton("Alternar para Jogador ${if (activePlayer == 0) 2 else 1}", "Troca tela e controles entre P1 e P2", onClick = onSwitchPlayer)
                                SetDivider()
                                SetPrefButton("Reiniciar Jogador 2", "Reinicia só o console 2 sem fechar o P1", onClick = onResetP2)
                                SetDivider()
                                SetPrefButton("Desconectar Link Cable", "Salva o P2 e volta ao modo 1 jogador", danger = true, onClick = onStopLink)
                            }
                        }
                        }

                        SetSectionHeader("MEMÓRIA E ARQUIVO .SAV")
                        SetSectionCard {
                            SetPrefButton("Exportar save (.sav)", "Salvar arquivo compatível com PC e outros apps", onClick = onExportSav)
                            SetDivider()
                            SetPrefButton("Importar save (.sav)", "Carregar progresso de um arquivo existente", onClick = onImportSav)
                        }

                        if (activeGame != null) {
                            SetSectionHeader(when (activeGame.sys) {
                                "gba" -> "CHEATS (GAMESHARK / CODEBREAKER / AR)"
                                "snes" -> "CHEATS (PRO ACTION REPLAY / GAME GENIE)"
                                "sms", "gg", "sg" -> "CHEATS (GAME GENIE / RAM)"
                                else -> "CHEATS (GAMESHARK / GAMEGENIE)"
                            })
                            SetSectionCard {
                                Column(modifier = Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                                        BasicTextField(
                                            value = cheatInput,
                                            onValueChange = { cheatInput = it.uppercase() },
                                            singleLine = false,
                                            maxLines = 4,
                                            textStyle = TextStyle(color = Color.White, fontSize = 12.sp, fontFamily = FontFamily.Monospace),
                                            cursorBrush = SolidColor(Color(0xFF9A78E6).t()),
                                            modifier = Modifier
                                                .weight(1f)
                                                .background(Color(0xFF111018).t(), RoundedCornerShape(8.dp))
                                                .border(1.dp, Color(0xFF2D2A3A).t(), RoundedCornerShape(8.dp))
                                                .padding(horizontal = 10.dp, vertical = 9.dp),
                                            decorationBox = { inner ->
                                                if (cheatInput.isEmpty()) {
                                                    val hint = when (activeGame.sys) {
                                                        "gba" -> "Ex: 82025840 0044 ou XXXXXXXX YYYYYYYY"
                                                        "snes" -> "Ex: 7E0DBE05 ou DD62-6DB4"
                                                        "sms", "gg", "sg" -> "Ex: 00A-3CB-6E2 ou 00C1A563 (RAM)"
                                                        else -> "Ex: 010FF6C5 ou XXX-YYY-ZZZ"
                                                    }
                                                    Text(hint, color = Color(0xFF6E6A80).t(), fontSize = 11.sp)
                                                }
                                                inner()
                                            }
                                        )
                                        Text(
                                            "Adicionar",
                                            color = Color.White,
                                            fontSize = 12.sp,
                                            fontWeight = FontWeight.SemiBold,
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(8.dp))
                                                .background(Color(0xFF6B47B5).t())
                                                .clickable {
                                                    val code = cheatInput.trim()
                                                    if (code.isNotEmpty()) {
                                                        onUpdateGameMeta(activeGame.copy(cheats = activeGame.cheats + code))
                                                        cheatInput = ""
                                                    }
                                                }
                                                .padding(horizontal = 12.dp, vertical = 9.dp)
                                        )
                                    }
                                    activeGame.cheats.forEachIndexed { idx, code ->
                                        Row(
                                            modifier = Modifier.fillMaxWidth().background(Color(0xFF13121A).t(), RoundedCornerShape(8.dp)).padding(horizontal = 10.dp, vertical = 7.dp),
                                            horizontalArrangement = Arrangement.SpaceBetween,
                                            verticalAlignment = Alignment.CenterVertically
                                        ) {
                                            Text(code, color = Color(0xFFD5C4FF).t(), fontFamily = FontFamily.Monospace, fontSize = 12.sp)
                                            Text("Remover", color = Color(0xFFFF6B84), fontSize = 11.sp, fontWeight = FontWeight.Medium, modifier = Modifier.clickable {
                                                onUpdateGameMeta(activeGame.copy(cheats = activeGame.cheats.filterIndexed { i, _ -> i != idx }))
                                            })
                                        }
                                    }
                                }
                            }

                            SetSectionHeader("NOTAS DO JOGO")
                            SetSectionCard {
                                BasicTextField(
                                    value = notesDraft,
                                    onValueChange = {
                                        notesDraft = it
                                        onUpdateGameMeta(activeGame.copy(notes = it))
                                    },
                                    textStyle = TextStyle(color = Color.White, fontSize = 13.sp),
                                    cursorBrush = SolidColor(Color(0xFF9A78E6).t()),
                                    modifier = Modifier.fillMaxWidth().padding(12.dp),
                                    decorationBox = { inner ->
                                        if (notesDraft.isEmpty()) Text("Anote senhas, objetivos ou onde parou...", color = Color(0xFF6E6A80).t(), fontSize = 12.sp)
                                        inner()
                                    }
                                )
                            }
                        }

                        val romKb = (cartInfo.getOrNull(3) ?: 0) / 1024
                        val sramKb = (cartInfo.getOrNull(4) ?: 0) / 1024
                        val cartDesc = if (activeGame?.sys == "sms" || activeGame?.sys == "gg" || activeGame?.sys == "sg") {
                            val map = if ((cartInfo.getOrNull(0) ?: 0) == 1) "Codemasters" else "Sega"
                            val sys = when (activeGame?.sys) { "gg" -> "Game Gear"; "sg" -> "SG-1000"; else -> "Master System" }
                            "$sys · mapper $map · RAM bateria ${sramKb}KB · ${romKb}KB ROM"
                        } else if (activeGame?.sys == "snes") {
                            val map = when (cartInfo.getOrNull(0) ?: 0) { 1 -> "HiROM"; 2 -> "ExHiROM"; else -> "LoROM" }
                            "SNES · $map · SRAM ${sramKb}KB · ${romKb}KB ROM"
                        } else if (activeGame?.sys == "gba" || (cartInfo.getOrNull(2) ?: 0) == 2) {
                            val savType = when (cartInfo.getOrNull(0) ?: 1) {
                                2 -> "Flash 64K"
                                3 -> "Flash 128K"
                                4 -> "EEPROM"
                                else -> "SRAM"
                            }
                            val rtcTag = if ((cartInfo.getOrNull(1) ?: 0) == 1) " + RTC" else ""
                            "GBA · $savType (${sramKb}KB)$rtcTag · ${romKb}KB ROM"
                        } else {
                            val mbcName = when (cartInfo.getOrNull(0) ?: 0) {
                                1 -> "MBC1"
                                3 -> if ((cartInfo.getOrNull(1) ?: 0) == 1) "MBC3 + RTC" else "MBC3"
                                5 -> "MBC5"
                                else -> "ROM Pura"
                            }
                            val modeName = if ((cartInfo.getOrNull(2) ?: 0) == 1) "CGB" else "DMG"
                            "$mbcName · $modeName · ${romKb}KB ROM · ${sramKb}KB SRAM"
                        }
                        SetSectionHeader("CARTUCHO E SESSÃO")
                        SetSectionCard {
                            Text(
                                cartDesc,
                                color = Color(0xFF9C98AE).t(),
                                fontSize = 12.sp,
                                modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp)
                            )
                            SetDivider()
                            SetPrefButton(
                                if (confirmResetPending) "Toque novamente para reiniciar" else "Reiniciar jogo",
                                "Reinicia o console mantendo o save na SRAM",
                                danger = confirmResetPending
                            ) {
                                if (settings.confirmReset && !confirmResetPending) confirmResetPending = true
                                else {
                                    confirmResetPending = false
                                    onResetGame()
                                }
                            }
                            SetDivider()
                            SetPrefButton("Sair para a biblioteca", "Encerra a sessão atual", onClick = onExitToHome)
                        }
                    }

                    "Controles" -> {
                        SetSectionHeader("LAYOUT NA TELA")
                        SetSectionCard {
                            SetPrefButton("Editar posição e tamanho", "Salva separado para modo vertical e horizontal", onClick = onEditLayout)
                            SetDivider()
                            SetSliderPref("Opacidade", "${(settings.op * 100).toInt()}%", settings.op, 0.2f..1f) { onUpdateSettings(settings.copy(op = it)) }
                            SetDivider()
                            SetSliderPref("Escala dos botões", String.format(Locale.US, "%.2fx", settings.sc), settings.sc, 0.7f..1.5f) { onUpdateSettings(settings.copy(sc = it)) }
                            SetDivider()
                            SetSliderPref("Zona morta do D-Pad", "${settings.dz}%", settings.dz.toFloat(), 8f..22f) { onUpdateSettings(settings.copy(dz = it.toInt())) }
                        }

                        SetSectionHeader("COMPORTAMENTO")
                        SetSectionCard {
                            SetChoiceRow("Estilo dos botões", listOf("3D Clássico", "Simples"), settings.btnStyle) { onUpdateSettings(settings.copy(btnStyle = it)) }
                            SetDivider()
                            SetSwitchRow("Inverter botões A / B", "Troca a posição de A e B na tela", settings.swapAB) { onUpdateSettings(settings.copy(swapAB = it)) }
                            SetDivider()
                            SetSwitchRow("Botão Auto-Fire A", "Adiciona botão AF de disparo rápido na tela", settings.autoFireBtn) { onUpdateSettings(settings.copy(autoFireBtn = it)) }
                            SetDivider()
                            SetSwitchRow("Exibir controles táteis", "Mostrar botões virtuais na tela", settings.pad) { onUpdateSettings(settings.copy(pad = it)) }
                            SetDivider()
                            SetSwitchRow("Ocultar com Gamepad", "Esconder toque ao usar controle físico", settings.hideOnPad) { onUpdateSettings(settings.copy(hideOnPad = it)) }
                            SetDivider()
                            SetSwitchRow("Vibração tátil", "Resposta háptica curta ao pressionar", settings.hap) { onUpdateSettings(settings.copy(hap = it)) }
                            SetDivider()
                            SetChoiceRow("Botão Turbo", listOf("Alternar", "Segurar"), if (settings.ffHold) 1 else 0) { onUpdateSettings(settings.copy(ffHold = it == 1)) }
                            SetDivider()
                            SetSwitchRow("Miniatura P2 no Link Local", "Mostra tela flutuante do outro jogador", settings.linkPip) { onUpdateSettings(settings.copy(linkPip = it)) }
                            SetDivider()
                            SetSwitchRow("Botão Rewind na tela", "Atalho rápido no canto superior", settings.rwBtn) { onUpdateSettings(settings.copy(rwBtn = it)) }
                            SetDivider()
                            SetSwitchRow("Quick Save / Load na tela", "Botões QS e QL no canto superior", settings.qslBtn) { onUpdateSettings(settings.copy(qslBtn = it)) }
                            SetDivider()
                            SetSwitchRow("Botão Gravar vídeo na tela", "Fica ao lado do Turbo; salva em Movies/Amethyst", settings.recBtn) { onUpdateSettings(settings.copy(recBtn = it)) }
                            SetDivider()
                            SetChoiceRow("Controle no vídeo", listOf("Ocultar", "Nas laterais"), settings.recInputOverlay) { onUpdateSettings(settings.copy(recInputOverlay = it)) }
                            SetDivider()
                            SetSwitchRow("Permitir diagonais no D-Pad", "Habilita 8 direções no direcional virtual", settings.dpadDiagonal) { onUpdateSettings(settings.copy(dpadDiagonal = it)) }
                            SetDivider()
                            SetChoiceRow("Força da vibração", listOf("Fraca", "Média", "Forte"), settings.hapticStrength) { onUpdateSettings(settings.copy(hapticStrength = it)) }
                            SetDivider()
                            SetChoiceRow("Frequência Auto-Fire", listOf("10 Hz", "15 Hz", "25 Hz"), settings.turboSpeed) { onUpdateSettings(settings.copy(turboSpeed = it)) }
                        }

                        SetSectionHeader("GAMEPAD E TECLADO")
                        SetSectionCard {
                            val mapItems = listOf("a" to "Botão A", "b" to "Botão B", "sel" to "Select", "start" to "Start", "ff" to "Turbo")
                            Row(
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(12.dp)
                            ) {
                                mapItems.forEach { (k, label) ->
                                    val active = mappingKeyTarget == k
                                    val code = settings.keymap[k]
                                    val txt = if (active) "$label: aperte..." else if (code != null) "$label (#$code)" else label
                                    Text(
                                        txt,
                                        color = Color.White,
                                        fontSize = 12.sp,
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(8.dp))
                                            .background(if (active) Color(0xFF6B47B5).t() else Color(0xFF262333).t())
                                            .clickable { onStartMappingKey(if (active) null else k) }
                                            .padding(horizontal = 12.dp, vertical = 8.dp)
                                    )
                                }
                            }
                        }
                    }

                    "Vídeo" -> {
                        SetSectionHeader("TELA E PROPORÇÃO")
                        SetSectionCard {
                            SetChoiceRow("Proporção", listOf("Original", "Preencher", "Pixel"), settings.fit) { onUpdateSettings(settings.copy(fit = it)) }
                            SetDivider()
                            SetSwitchRow("Moldura do portátil", "Exibir borda ao redor da tela 10:9", settings.bezel) { onUpdateSettings(settings.copy(bezel = it)) }
                            SetDivider()
                            // Filtro de imagem (vale também para o vídeo gravado). "HQ" abre a escolha do tipo.
                            SetChoiceRow("Filtro", listOf("Pixelado", "Suave", "Nítido", "HQ"), settings.lin.coerceAtMost(3)) {
                                onUpdateSettings(settings.copy(lin = if (it == 3) (if (settings.lin >= 3) settings.lin else 4) else it))
                            }
                            if (settings.lin >= 3) {
                                SetDivider()
                                SetChoiceRow("Tipo de filtro HQ", listOf("Scale2x", "xBR 2x", "xBR 4x"), settings.lin - 3) { onUpdateSettings(settings.copy(lin = 3 + it)) }
                            }
                            SetDivider()
                            SetChoiceRow("Efeito LCD", listOf("Nenhum", "Scan", "Grade", "Ambos"), settings.fx) { onUpdateSettings(settings.copy(fx = it)) }
                            SetDivider()
                            SetChoiceRow("LCD Ghosting", listOf("Off", "Suave", "Forte"), if (settings.ghost <= 0.05f) 0 else if (settings.ghost < 0.45f) 1 else 2) {
                                val g = when (it) { 1 -> 0.32f; 2 -> 0.55f; else -> 0f }
                                onUpdateSettings(settings.copy(ghost = g))
                            }
                        }

                        SetSectionHeader("CALIBRAÇÃO DE COR")
                        SetSectionCard {
                            SetSwitchRow("Correção de Cor LCD", "Compensa cores estouradas de GBC/GBA na tela OLED", settings.lcdColor) { onUpdateSettings(settings.copy(lcdColor = it)) }
                            SetDivider()
                            SetSliderPref("Brilho", "${(settings.bright * 100).toInt()}%", settings.bright, 0.7f..1.3f) { onUpdateSettings(settings.copy(bright = it)) }
                            SetDivider()
                            SetSliderPref("Contraste", "${(settings.contrast * 100).toInt()}%", settings.contrast, 0.7f..1.4f) { onUpdateSettings(settings.copy(contrast = it)) }
                            SetDivider()
                            SetSliderPref("Saturação", "${(settings.sat * 100).toInt()}%", settings.sat, 0.5f..1.4f) { onUpdateSettings(settings.copy(sat = it)) }
                            if ((settingsSys == "gb" || settingsSys == "gbc")) {
                                SetDivider()
                                SetChoiceRow("Paleta GB", listOf("Verde", "Cinza", "Âmbar", "Contraste", "Custom"), settings.pal) { onUpdateSettings(settings.copy(pal = it)) }
                            }
                            if ((settingsSys == "gb" || settingsSys == "gbc") && settings.pal == 4) {
                                SetDivider()
                                val presets = listOf(0xFF9BBC0FL, 0xFF8BAC0FL, 0xFF306230L, 0xFF0F380FL, 0xFFE6D6FFL, 0xFF9A78E6L, 0xFF4B327EL, 0xFF18102CL, 0xFFFFFFFFL, 0xFFFFB86CL, 0xFF8F3D00L, 0xFF220B00L)
                                Row(
                                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    modifier = Modifier.padding(12.dp)
                                ) {
                                    Text("Toque para trocar cores:", color = Color(0xFF9C98AE).t(), fontSize = 12.sp, modifier = Modifier.weight(1f))
                                    for (idx in 0..3) {
                                        val c = settings.customPal.getOrElse(idx) { 0xFFFFFFFFL }
                                        Box(
                                            modifier = Modifier
                                                .size(26.dp)
                                                .clip(RoundedCornerShape(6.dp))
                                                .background(Color(c))
                                                .border(1.dp, Color(0x88FFFFFF), RoundedCornerShape(6.dp))
                                                .clickable {
                                                    val nextC = presets[(presets.indexOf(c) + 1) % presets.size]
                                                    val list = settings.customPal.toMutableList()
                                                    while (list.size < 4) list.add(0xFF000000L)
                                                    list[idx] = nextC
                                                    onUpdateSettings(settings.copy(customPal = list))
                                                }
                                        )
                                    }
                                }
                            }
                        }

                        SetSectionHeader("DESEMPENHO E VELOCIDADE")
                        SetSectionCard {
                            SetChoiceRow("Escala GPU Mali", listOf("Auto", "100%", "75%", "50%"), settings.resScale) { onUpdateSettings(settings.copy(resScale = it)) }
                            SetDivider()
                            SetChoiceRow("Pular quadros", listOf("Não", "Auto", "1", "2"), settings.fs) { onUpdateSettings(settings.copy(fs = it)) }
                            SetDivider()
                            SetChoiceRow("Velocidade Turbo", listOf("2x", "3x", "4x", "6x", "8x", "10x"), settings.spd) { onUpdateSettings(settings.copy(spd = it)) }
                            SetDivider()
                            SetSwitchRow("Habilitar Slow Motion", "Mostrar opção 0.5x no menu do jogo", settings.slowMo) { onUpdateSettings(settings.copy(slowMo = it)) }
                            SetDivider()
                            SetSwitchRow("Economia de bateria", "Limita renderização visual para 30 FPS", settings.batSaver) { onUpdateSettings(settings.copy(batSaver = it)) }
                            SetDivider()
                            SetChoiceRow("Limite de FPS", listOf("60 FPS", "59.7 Hz", "Livre"), settings.fpsLimitMode) { onUpdateSettings(settings.copy(fpsLimitMode = it)) }
                            SetDivider()
                            SetSwitchRow("Sincronia VSync", "Evita rasgos de imagem na tela", settings.vsyncMode) { onUpdateSettings(settings.copy(vsyncMode = it)) }
                            SetDivider()
                            SetSwitchRow("Escala Inteira Pixel-Perfect", "Mantém pixels exatos sem distorção", settings.integerScale) { onUpdateSettings(settings.copy(integerScale = it)) }
                            SetDivider()
                            SetSwitchRow("Vinheta Retro", "Escurecimento suave nas bordas da tela", settings.vignette) { onUpdateSettings(settings.copy(vignette = it)) }
                            SetDivider()
                            SetSliderPref("Nitidez Extra", "${(settings.sharpness * 100).toInt()}%", settings.sharpness, 0f..1f) { onUpdateSettings(settings.copy(sharpness = it)) }
                            SetDivider()
                            SetChoiceRow("Temperatura de Cor", listOf("Neutra", "Quente", "Fria"), settings.colorTemp) { onUpdateSettings(settings.copy(colorTemp = it)) }
                            SetDivider()
                            SetChoiceRow("Curva Gamma", listOf("Padrão", "GBA Real", "Alto"), settings.gammaMode) { onUpdateSettings(settings.copy(gammaMode = it)) }
                            SetDivider()
                            SetChoiceRow("Colunas da Grade", listOf("Auto", "3", "4", "5"), settings.gridColumns) { onUpdateSettings(settings.copy(gridColumns = it)) }
                        }
                    }

                    "Áudio" -> {
                        SetSectionHeader("SAÍDA DE SOM")
                        SetSectionCard {
                            SetSwitchRow("Som ativado", "Reproduzir áudio via AAudio nativo", !settings.mute) { onUpdateSettings(settings.copy(mute = !it)) }
                            SetDivider()
                            SetSliderPref("Volume", "${(settings.vol * 100).toInt()}%", settings.vol, 0f..1.5f) { onUpdateSettings(settings.copy(vol = it)) }
                            SetDivider()
                            SetChoiceRow("Qualidade", listOf("Econômica", "Padrão"), settings.aq) { onUpdateSettings(settings.copy(aq = it)) }
                            SetDivider()
                            SetChoiceRow("Filtro de Som", listOf("Nítido", "Suave", "Puro"), settings.audioFilter) { onUpdateSettings(settings.copy(audioFilter = it)) }
                            SetDivider()
                            SetChoiceRow("Buffer", listOf("Baixo", "Normal", "Seguro"), settings.lat) { onUpdateSettings(settings.copy(lat = it)) }
                            SetDivider()
                            SetSwitchRow("Pausar em chamadas", "Respeitar foco de áudio do sistema", settings.audioFocus) { onUpdateSettings(settings.copy(audioFocus = it)) }
                            SetDivider()
                            SetSwitchRow("Silenciar no Turbo", "Mudo automático durante Fast Forward", settings.muteInFf) { onUpdateSettings(settings.copy(muteInFf = it)) }
                            SetDivider()
                            SetSliderPref("Reforço de Graves", "${(settings.audioBass * 100).toInt()}%", settings.audioBass, 0f..1f) { onUpdateSettings(settings.copy(audioBass = it)) }
                            SetDivider()
                            SetSliderPref("Separação Estéreo", "${(settings.audioStereoSep * 100).toInt()}%", settings.audioStereoSep, 0f..1f) { onUpdateSettings(settings.copy(audioStereoSep = it)) }
                        }
                    }

                    "Sistema" -> {
                        SetSectionHeader("BIBLIOTECA E ROMS")
                        SetSectionCard {
                            SetPrefButton("Adicionar pasta de ROMs", "Importa .gb, .gbc, .gba, .sfc, .smc, .sms, .gg e .sg (inclusive .zip)", onClick = onPickFolder)
                            SetDivider()
                            SetPrefButton("Adicionar arquivo ROM", "Selecionar arquivos individuais (.gb, .gbc, .gba, .sfc, .smc, .sms, .gg, .sg, .zip)", onClick = onPickFiles)
                            if ((settingsSys == "gb" || settingsSys == "gbc")) {
                                SetDivider()
                                SetChoiceRow("Modelo de hardware", listOf("Auto", "DMG", "CGB"), settings.sysm) { onUpdateSettings(settings.copy(sysm = it)) }
                                SetDivider()
                                SetSwitchRow("Colorizar jogos DMG", "Aplica paleta colorida automática", settings.gbColorizeDmg) { onUpdateSettings(settings.copy(gbColorizeDmg = it)) }
                            } else if (settingsSys == "gba") {
                                SetDivider()
                                SetChoiceRow("Tipo de Save GBA", listOf("Auto", "SRAM", "F64", "F128", "EEP"), settings.gbaSaveType) { onUpdateSettings(settings.copy(gbaSaveType = it)) }
                                SetDivider()
                                SetSwitchRow("Pular intro BIOS GBA", "Inicia o jogo diretamente sem logo", settings.gbaBiosSkip) { onUpdateSettings(settings.copy(gbaBiosSkip = it)) }
                                SetDivider()
                                SetSwitchRow("Otimizar Idle-Loop GBA", "Economiza CPU em esperas do jogo", settings.gbaIdleLoop) { onUpdateSettings(settings.copy(gbaIdleLoop = it)) }
                                SetDivider()
                                SetSwitchRow("Forçar RTC (Relógio)", "Ativa chip S-3511A mesmo sem tag no cabeçalho", settings.gbaRtcForce) { onUpdateSettings(settings.copy(gbaRtcForce = it)) }
                                SetDivider()
                                SetPrefButton(
                                    if (hasGbaBios) "BIOS GBA: Externa Ativa (Trocar)" else "Importar gba_bios.bin (Opcional)",
                                    if (hasGbaBios) "Toque para escolher outra BIOS de 16KB" else "Padrão usa BIOS HLE 100% original do Amethyst",
                                    onClick = onPickGbaBios
                                )
                                if (hasGbaBios) {
                                    SetDivider()
                                    SetPrefButton("Remover BIOS externa", "Voltar a usar BIOS HLE integrada", danger = true, onClick = onClearGbaBios)
                                }
                            }
                        }

                        SetSectionHeader("SAVES, LINK E REWIND")
                        SetSectionCard {
                            SetChoiceRow("Auto-save SRAM", listOf("Não", "15s", "Pausa"), settings.asv) { onUpdateSettings(settings.copy(asv = it)) }
                            if ((settingsSys == "gb" || settingsSys == "gbc")) {
                                SetDivider()
                                SetSwitchRow("Save separado (.sav2) para P2", "Protege seu save principal durante trocas no Link", settings.linkP2SeparateSav) { onUpdateSettings(settings.copy(linkP2SeparateSav = it)) }
                            }
                            SetDivider()
                            SetSwitchRow("Auto-Save / Auto-Load State", "Retoma do ponto exato ao reabrir o jogo", settings.autoState) { onUpdateSettings(settings.copy(autoState = it)) }
                            SetDivider()
                            SetSwitchRow("Rewind (Voltar no tempo)", "Mantém histórico recente na memória RAM", settings.rewindOn) { onUpdateSettings(settings.copy(rewindOn = it)) }
                        }

                        SetSectionHeader("INTERFACE E INDICADORES")
                        SetSectionCard {
                            SetThemeRow(settings.themeId) { onUpdateSettings(settings.copy(themeId = it)) }
                            SetDivider()
                            SetSwitchRow("Continuar último jogo no Hub", "Exibe atalho rápido na tela inicial", settings.quickResumeHub) { onUpdateSettings(settings.copy(quickResumeHub = it)) }
                            SetDivider()
                            SetSwitchRow("Mostrar contador de FPS", "Exibe taxa de quadros no canto superior", settings.sfps) { onUpdateSettings(settings.copy(sfps = it)) }
                            SetDivider()
                            SetSwitchRow("Relógio e bateria na tela", "Mostra hora e carga durante o jogo", settings.showClockBat) { onUpdateSettings(settings.copy(showClockBat = it)) }
                            SetDivider()
                            SetSwitchRow("Selo de velocidade", "Indica 2x–10x ou 0.5x quando ativo", settings.showFfBadge) { onUpdateSettings(settings.copy(showFfBadge = it)) }
                            SetDivider()
                            SetSwitchRow("Confirmar antes de reiniciar", "Evita reinício acidental no menu", settings.confirmReset) { onUpdateSettings(settings.copy(confirmReset = it)) }
                        }

                        val (romB, savB, cacheB) = remember(cacheRefresh) { storage.storageSummary() }
                        fun fmtSz(b: Long): String = if (b >= 1024 * 1024) String.format(Locale.US, "%.1f MB", b / 1048576f) else "${(b / 1024).coerceAtLeast(if (b > 0) 1 else 0)} KB"

                        SetSectionHeader("BACKUP COMPLETO (.ZIP) E ARMAZENAMENTO")
                        SetSectionCard {
                            Text(
                                "Uso: ROMs ${fmtSz(romB)} · Saves ${fmtSz(savB)} · States/Capas ${fmtSz(cacheB)}",
                                color = Color(0xFF9C98AE).t(),
                                fontSize = 12.sp,
                                modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp)
                            )
                            SetDivider()
                            SetPrefButton("Exportar backup completo (.zip)", "Inclui todos os saves (.sav/.rtc), states, perfil e SHA-256", onClick = onExportBackup)
                            SetDivider()
                            SetPrefButton("Importar backup completo (.zip)", "Verifica SHA-256 e cria cópia de segurança antes de restaurar", onClick = onImportBackup)
                            SetDivider()
                            SetPrefButton("Limpar cache de capas", "Remove apenas miniaturas sem apagar seus saves (.sav)", onClick = {
                                storage.clearCoverCache()
                                cacheRefresh++
                            })
                            SetDivider()
                            SetPrefButton("Limpar todos os save states", "Remove estados salvos mantendo a SRAM", onClick = {
                                onClearStates()
                                cacheRefresh++
                            })
                            SetDivider()
                            SetPrefButton("Restaurar padrões (${settingsSys.uppercase()})", "Volta apenas as opções deste emulador para o padrão original", danger = true, onClick = onResetDefaults)
                        }

                        val errCnt = remember(logRefresh) { AppLog.errorCount() }
                        SetSectionHeader("DIAGNÓSTICO E LOGS")
                        SetSectionCard {
                            SetPrefButton(
                                if (showLogs) "Ocultar logs do sistema" else "Ver logs do sistema (${AppLog.all().size} · $errCnt erros)",
                                "Registra carregamento de ROMs, Link Cable e falhas",
                                onClick = { showLogs = !showLogs; logRefresh++ }
                            )
                            if (showLogs) {
                                SetDivider()
                                Column(modifier = Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                        SetActionBtn("Copiar Logs", Modifier.weight(1f)) {
                                            clipboard.setText(AnnotatedString(AppLog.asText().ifEmpty { "Sem logs." }))
                                        }
                                        SetActionBtn("Limpar", Modifier.weight(1f)) {
                                            AppLog.clear()
                                            logRefresh++
                                        }
                                    }
                                    val items = remember(logRefresh) { AppLog.all().take(40) }
                                    if (items.isEmpty()) {
                                        Text("Nenhum evento registrado ainda.", color = Color(0xFF7D7990).t(), fontSize = 11.sp)
                                    } else {
                                        items.forEach { e ->
                                            val col = when (e.level) {
                                                "ERROR" -> Color(0xFFFF6B84)
                                                "WARN" -> Color(0xFFFFD23F)
                                                else -> Color(0xFFB5AACF).t()
                                            }
                                            Text(
                                                "[${e.time}] ${e.level}: ${e.msg}",
                                                color = col,
                                                fontSize = 10.sp,
                                                fontFamily = FontFamily.Monospace
                                            )
                                        }
                                    }
                                }
                            }
                        }

                        SetSectionHeader("SOBRE, CRÉDITOS E LICENÇAS")
                        SetSectionCard {
                            SetCreditRow("Aviso legal", NINTENDO_DISCLAIMER)
                            SetDivider()
                            SetCreditRow("Licença do Amethyst", "© 2026 Irinel Studio. Software livre sob a GNU GPL versão 3 (GPLv3).")
                            SetDivider()
                            SetCreditRow("Filtro xBR", "Algoritmo por Hyllian; limiares de cor (hqx) por Maxim Stepin.")
                            SetDivider()
                            SetCreditRow("Filtro Scale2x", "Algoritmo de Andrea Mazzoleni.")
                            SetDivider()
                            SetCreditRow("Sinopses dos jogos", "Fonte: Wikipédia (CC BY-SA). Textos dos colaboradores da Wikipédia.")
                            SetDivider()
                            SetCreditRow("Dados dos jogos", "Fonte: Wikidata (CC0).")
                            SetDivider()
                            SetCreditRow("Capas dos jogos", "Baixadas do acervo libretro-thumbnails. As capas pertencem aos respectivos donos dos jogos.")
                            SetDivider()
                            SetCreditRow("Bibliotecas AndroidX / Jetpack Compose", "© The Android Open Source Project. Licença Apache 2.0.")
                        }
                    }
                }
            }
            }
        }
    }
}

@Composable
fun ProfileModal(
    profile: ProfileData,
    games: List<GameMeta>,
    storage: AmethystStorage,
    onUpdateProfile: (ProfileData) -> Unit,
    onPickPhoto: () -> Unit,
    onExportPng: (Long, Int, String, GameMeta?) -> Unit,
    onExportBackup: () -> Unit,
    onImportBackup: () -> Unit,
    onToast: (String) -> Unit,
    onOpenRecordings: () -> Unit = {},
    onClose: () -> Unit
) {
    val totMs = remember(games) { games.sumOf { it.playedMs } }
    val mins = totMs / 60000L
    val lv = playerLevel(games)
    val xpPct = ((mins % 10) / 10f).coerceIn(0.08f, 1f)
    val rank = when {
        lv >= 40 -> "Lenda Retrô"
        lv >= 20 -> "Mestre 8-Bit"
        lv >= 8 -> "Explorador"
        else -> "Novato"
    }
    val byTime = remember(games) { games.sortedByDescending { it.playedMs } }
    val favG = byTime.firstOrNull()?.takeIf { it.playedMs > 0L }
    val photoBmp = rememberDiskBitmap(profile.photoPath)
    var nameDraft by remember(profile.name) { mutableStateOf(profile.name) }

    val badges = listOf(
        Triple("Cartucho", Color(0xFF9A78E6).t(), games.isNotEmpty()),
        Triple("Coleção", Color(0xFF4FD1C5), games.size >= 5),
        Triple("Maratona", Color(0xFFFFD23F), mins >= 30),
        Triple("Veterano", Color(0xFFFF7A9E), mins >= 120),
        Triple("Colorido", Color(0xFF63B3ED), games.any { it.sys == "gbc" }),
        Triple("Curador", Color(0xFF4FF08A), games.any { it.fav })
    )
    val unlockedCnt = badges.count { it.third }

    // Entrada do cartão: ele "vira" de leve para a frente
    val enter = remember { Animatable(0f) }
    LaunchedEffect(Unit) { enter.animateTo(1f, spring(dampingRatio = 0.72f, stiffness = 180f)) }
    val holo = rememberInfiniteTransition(label = "holo")
    val sheen = holo.animateFloat(
        initialValue = -0.6f,
        targetValue = 1.6f,
        animationSpec = infiniteRepeatable(tween(3800, easing = LinearEasing), RepeatMode.Restart),
        label = "sheen"
    )

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xD9050309).t())
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        val panelW = if (maxWidth > 980.dp) 940.dp else maxWidth * 0.95f
        val panelShape = RoundedCornerShape(24.dp)
        Row(
            modifier = Modifier
                .width(panelW)
                .fillMaxHeight(0.92f)
                .clip(panelShape)
                .background(Amy.Panel)
                .border(1.dp, Amy.Stroke, panelShape)
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
                .padding(16.dp),
            horizontalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            // Lado esquerdo: o cartão em si
            Column(
                modifier = Modifier
                    .weight(1.15f)
                    .fillMaxHeight()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                PlayerCardFace(
                    profile = profile,
                    photo = photoBmp,
                    name = nameDraft,
                    onNameChange = {
                        if (it.length <= 18) {
                            nameDraft = it
                            onUpdateProfile(profile.copy(name = it.trim().ifEmpty { "Player 1" }))
                        }
                    },
                    level = lv,
                    rank = rank,
                    xpPct = xpPct * enter.value.coerceIn(0f, 1f),
                    gamesCount = games.size,
                    totalMs = totMs,
                    unlocked = unlockedCnt,
                    sheen = sheen,
                    onPickPhoto = onPickPhoto,
                    modifier = Modifier
                        .fillMaxWidth()
                        .aspectRatio(1.586f)
                        .graphicsLayer {
                            val e = enter.value
                            rotationX = (1f - e) * 22f
                            scaleX = 0.9f + 0.1f * e
                            scaleY = 0.9f + 0.1f * e
                            alpha = e.coerceIn(0f, 1f)
                            cameraDistance = 14f * density
                        }
                )

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(7.dp)
                ) {
                    AmyLabel("Avatar")
                    for (i in 0..3) {
                        val on = profile.photoPath.isEmpty() && profile.av == i
                        val stroke by animateColorAsState(if (on) Amy.Gold else Amy.StrokeSoft, tween(200), label = "avStroke")
                        Box(
                            modifier = Modifier
                                .amyClick(pressedScale = 0.9f) { onUpdateProfile(profile.copy(av = i, photoPath = "")) }
                                .size(30.dp)
                                .clip(RoundedCornerShape(9.dp))
                                .background(if (on) Amy.SurfaceHi else Amy.Surface)
                                .border(1.5.dp, stroke, RoundedCornerShape(9.dp))
                                .padding(4.dp)
                        ) {
                            PixelAvatarCanvas(i, Modifier.fillMaxSize())
                        }
                    }
                    AmyButton("Foto", kind = AmyButtonKind.Ghost, glyph = Glyph.Image, compact = true, onClick = onPickPhoto)
                    Spacer(Modifier.weight(1f))
                    AmyButton("Baixar PNG", kind = AmyButtonKind.Gold, glyph = Glyph.Save, compact = true) {
                        onExportPng(totMs, lv, rank, favG)
                    }
                }
            }

            // Lado direito: insígnias, favorito, uso e cofre de saves
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        AmyLabel("Perfil do jogador", Amy.AccentHi)
                        Text("Conquistas e coleção", color = Amy.Text, fontSize = 16.sp, fontWeight = FontWeight.ExtraBold)
                    }
                    AmyIconToggle(Glyph.Close, false, onClick = onClose)
                }

                // Insígnias em 2 linhas de 3
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        AmyLabel("Insígnias")
                        Text("$unlockedCnt / ${badges.size}", color = Amy.Gold, fontSize = 10.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                    }
                    badges.chunked(3).forEachIndexed { row, chunk ->
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            chunk.forEachIndexed { col, (nm, c, ok) ->
                                BadgeMedal(nm, c, ok, Modifier.weight(1f).amyEnter(row * 3 + col, 10.dp))
                            }
                        }
                    }
                }

                // Jogo favorito por tempo
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(Amy.Surface)
                        .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(14.dp))
                        .padding(10.dp),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    val favBmp = favG?.let { rememberDiskBitmap(it.coverPath) }
                    Box(
                        modifier = Modifier
                            .size(46.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(Amy.SurfaceHi),
                        contentAlignment = Alignment.Center
                    ) {
                        if (favBmp != null) Image(favBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                        else Text(favG?.let { Amy.sysShort(it.sys) } ?: "?", color = Amy.TextDim, fontWeight = FontWeight.Bold, fontSize = 11.sp)
                    }
                    Column(modifier = Modifier.weight(1f)) {
                        AmyLabel("Mais jogado", Amy.Gold)
                        Text(favG?.title ?: "Jogue uma ROM para definir", color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        if (favG != null) {
                            Text("${Amy.sysName(favG.sys)} · ${formatPlaytime(favG.playedMs)}", color = Amy.TextDim, fontSize = 10.sp)
                        }
                    }
                }

                // Tabela de uso
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(Amy.Surface)
                        .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(14.dp))
                        .padding(12.dp),
                    verticalArrangement = Arrangement.spacedBy(7.dp)
                ) {
                    AmyLabel("Tempo por jogo")
                    if (byTime.isEmpty()) {
                        Text("Nenhum registro de uso ainda.", color = Amy.TextDim, fontSize = 11.sp)
                    } else {
                        byTime.take(6).forEach { g ->
                            val pct = if (totMs > 0) (g.playedMs.toFloat() / totMs).coerceIn(0f, 1f) else 0f
                            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                Box(
                                    Modifier
                                        .size(6.dp)
                                        .clip(RoundedCornerShape(2.dp))
                                        .background(Amy.sysColor(g.sys))
                                )
                                Text(g.title, color = Amy.Text, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1.6f))
                                Box(
                                    modifier = Modifier
                                        .weight(1f)
                                        .height(5.dp)
                                        .clip(RoundedCornerShape(99.dp))
                                        .background(Amy.SurfaceHi)
                                ) {
                                    Box(
                                        modifier = Modifier
                                            .fillMaxHeight()
                                            .fillMaxWidth(pct * enter.value.coerceIn(0f, 1f))
                                            .background(Brush.horizontalGradient(listOf(Amy.Accent, Amy.AccentHi)))
                                    )
                                }
                                Text(formatPlaytime(g.playedMs), color = Amy.TextDim, fontSize = 10.sp, fontFamily = FontFamily.Monospace, modifier = Modifier.width(52.dp), textAlign = TextAlign.End, maxLines = 1)
                            }
                        }
                    }
                }

                // Cofre de Saves (Backup Seguro)
                var vaultRefresh by remember { mutableIntStateOf(0) }
                val (savCnt, staCnt, lastBakMs) = remember(vaultRefresh, games.size) { storage.backupStats() }
                val localSnaps = remember(vaultRefresh) { storage.listLocalSnapshots() }
                val lastBakStr = remember(lastBakMs) {
                    if (lastBakMs <= 0L) "nenhum backup externo ainda"
                    else java.text.SimpleDateFormat("dd/MM/yyyy HH:mm", Locale.getDefault()).format(java.util.Date(lastBakMs))
                }
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(Amy.Surface)
                        .border(1.dp, Amy.Success.copy(alpha = 0.25f), RoundedCornerShape(14.dp))
                        .padding(12.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    AmyLabel("Cofre de saves (SHA-256)", Amy.Success)
                    Text(
                        "$savCnt saves (.sav) · $staCnt states · último: $lastBakStr",
                        color = Amy.TextDim,
                        fontSize = 10.sp
                    )
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        SetActionBtn("Exportar tudo (.zip)", Modifier.weight(1f)) { onExportBackup() }
                        SetActionBtn("Restaurar (.zip)", Modifier.weight(1f)) { onImportBackup() }
                    }
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        SetActionBtn("Gravações de vídeo", Modifier.weight(1f)) { onOpenRecordings() }
                    }
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        SetActionBtn("Criar cópia local", Modifier.weight(1f)) {
                            val f = storage.createLocalSafetySnapshot("cofre")
                            vaultRefresh++
                            onToast(if (f != null) "Cópia segura criada no Cofre!" else "Erro ao criar cópia local")
                        }
                        if (localSnaps.isNotEmpty()) {
                            SetActionBtn("Restaurar última", Modifier.weight(1f)) {
                                val ok = storage.restoreLocalSnapshot(localSnaps.first())
                                vaultRefresh++
                                onToast(if (ok) "Última cópia local restaurada!" else "Falha ao restaurar cópia")
                            }
                        }
                    }
                }
            }
        }
    }
}

/** A face do Cartão do Jogador: fundo com guilhoché, borda dourada, chip e brilho holográfico. */
@Composable
private fun PlayerCardFace(
    profile: ProfileData,
    photo: ImageBitmap?,
    name: String,
    onNameChange: (String) -> Unit,
    level: Int,
    rank: String,
    xpPct: Float,
    gamesCount: Int,
    totalMs: Long,
    unlocked: Int,
    sheen: State<Float>,
    onPickPhoto: () -> Unit,
    modifier: Modifier
) {
    val shape = RoundedCornerShape(20.dp)
    Box(
        modifier = modifier
            .shadow(20.dp, shape, ambientColor = Amy.Accent, spotColor = Amy.Accent)
            .clip(shape)
            .background(
                Brush.linearGradient(
                    listOf(Color(0xFF2D1756).t(), Color(0xFF170C2E).t(), Color(0xFF0C0618).t()),
                    start = Offset.Zero,
                    end = Offset.Infinite
                )
            )
            .drawBehind {
                val w = size.width
                val h = size.height
                // Guilhoché: anéis finos saindo do canto superior direito
                for (i in 1..16) {
                    drawCircle(
                        color = Color(0x0FC6A9FF).t(),
                        radius = h * 0.12f * i,
                        center = Offset(w * 1.02f, -h * 0.08f),
                        style = androidx.compose.ui.graphics.drawscope.Stroke(width = 1.1f)
                    )
                }
                // Facetas de gema grandes no fundo
                val p = Path().apply {
                    moveTo(w * 0.62f, h * 1.05f); lineTo(w * 0.78f, h * 0.42f); lineTo(w * 1.05f, h * 0.55f)
                    moveTo(w * 0.78f, h * 0.42f); lineTo(w * 0.96f, h * 1.05f)
                }
                drawPath(p, Color(0x14C6A9FF).t(), style = androidx.compose.ui.graphics.drawscope.Stroke(width = 1.4f))
            }
            .drawWithContent {
                drawContent()
                // Brilho holográfico que atravessa o cartão
                val s = sheen.value
                val w = size.width
                val h = size.height
                drawRect(
                    Brush.linearGradient(
                        listOf(Color.Transparent, Color(0x1AC6A9FF).t(), Color(0x26FFE6A3), Color(0x1A7EE8FA), Color.Transparent),
                        start = Offset(w * (s - 0.35f), 0f),
                        end = Offset(w * (s + 0.05f), h)
                    )
                )
            }
            .border(1.5.dp, Brush.linearGradient(listOf(Amy.GoldHi, Amy.GoldDeep, Amy.Gold, Amy.GoldDeep, Amy.GoldHi)), shape)
            .padding(16.dp)
    ) {
        Column(
            modifier = Modifier.fillMaxSize(),
            verticalArrangement = Arrangement.SpaceBetween
        ) {
            // Topo: marca e ID
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                AmethystGemIcon(Modifier.size(20.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text("AMETHYST", color = Amy.GoldHi, fontSize = 11.sp, fontWeight = FontWeight.Black, letterSpacing = 3.sp)
                    AmyLabel("Cartão do Jogador", Amy.TextDim)
                }
                Column(horizontalAlignment = Alignment.End) {
                    AmyLabel("ID")
                    Text(profile.id, color = Amy.Text, fontSize = 11.sp, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, maxLines = 1)
                }
            }

            // Meio: avatar, nome, nível e XP
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(14.dp)
            ) {
                Box(
                    modifier = Modifier
                        .amyClick(pressedScale = 0.94f, onClick = onPickPhoto)
                        .size(76.dp)
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .clip(RoundedCornerShape(18.dp))
                            .background(Brush.radialGradient(listOf(Color(0xFF3A2470).t(), Color(0xFF120A22).t())))
                            .border(2.dp, Brush.linearGradient(listOf(Amy.GoldHi, Amy.Accent, Amy.GoldDeep)), RoundedCornerShape(18.dp)),
                        contentAlignment = Alignment.Center
                    ) {
                        if (photo != null) {
                            Image(photo, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                        } else {
                            PixelAvatarCanvas(profile.av, Modifier.fillMaxSize(0.74f))
                        }
                    }
                    Box(
                        modifier = Modifier
                            .align(Alignment.BottomEnd)
                            .size(20.dp)
                            .clip(RoundedCornerShape(7.dp))
                            .background(Amy.Gold)
                            .border(1.5.dp, Color(0xFF170C2E).t(), RoundedCornerShape(7.dp)),
                        contentAlignment = Alignment.Center
                    ) {
                        AmyGlyph(Glyph.Image, Color(0xFF170C2E).t(), Modifier.size(11.dp))
                    }
                }

                Column(
                    modifier = Modifier.weight(1f),
                    verticalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    BasicTextField(
                        value = name,
                        onValueChange = onNameChange,
                        singleLine = true,
                        textStyle = TextStyle(color = Amy.Text, fontWeight = FontWeight.Black, fontSize = 19.sp),
                        cursorBrush = SolidColor(Amy.Gold),
                        modifier = Modifier
                            .fillMaxWidth()
                            .drawBehind {
                                drawLine(Color(0x33FFFFFF), Offset(0f, size.height + 2f), Offset(size.width, size.height + 2f), 1f)
                            }
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(7.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            "LV $level",
                            color = Color(0xFF1A1030).t(),
                            fontWeight = FontWeight.Black,
                            fontSize = 11.sp,
                            fontFamily = FontFamily.Monospace,
                            modifier = Modifier
                                .background(Brush.horizontalGradient(listOf(Amy.GoldHi, Amy.Gold)), RoundedCornerShape(6.dp))
                                .padding(horizontal = 7.dp, vertical = 2.dp)
                        )
                        Text(rank.uppercase(), color = Amy.GoldHi, fontSize = 10.sp, fontWeight = FontWeight.Bold, letterSpacing = 1.2.sp, maxLines = 1)
                    }
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(5.dp)
                            .clip(RoundedCornerShape(99.dp))
                            .background(Color(0x22FFFFFF))
                    ) {
                        Box(
                            modifier = Modifier
                                .fillMaxHeight()
                                .fillMaxWidth(xpPct.coerceIn(0f, 1f))
                                .background(Brush.horizontalGradient(listOf(Amy.Accent, Amy.AccentHi, Amy.GoldHi)))
                        )
                    }
                    Text(
                        "${(xpPct * 100).toInt()}% para o LV ${(level + 1).coerceAtMost(99)}",
                        color = Amy.TextDim,
                        fontSize = 9.sp,
                        fontFamily = FontFamily.Monospace
                    )
                }

                CardChip(Modifier.size(34.dp, 26.dp))
            }

            // Base: estatísticas
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.Bottom
            ) {
                PlayerStat("$gamesCount", "Jogos")
                PlayerStat(formatPlaytime(totalMs), "Tempo")
                PlayerStat("$unlocked/6", "Insígnias")
            }
        }
    }
}

/** Chip dourado de cartão, detalhe "premium" do Cartão do Jogador. */
@Composable
private fun CardChip(modifier: Modifier) {
    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        drawRoundRect(
            Brush.linearGradient(listOf(Amy.GoldHi, Amy.Gold, Amy.GoldDeep)),
            cornerRadius = CornerRadius(h * 0.22f)
        )
        val c = Color(0x66704C14)
        drawLine(c, Offset(0f, h * 0.36f), Offset(w * 0.34f, h * 0.36f), 1.2f)
        drawLine(c, Offset(0f, h * 0.64f), Offset(w * 0.34f, h * 0.64f), 1.2f)
        drawLine(c, Offset(w * 0.66f, h * 0.36f), Offset(w, h * 0.36f), 1.2f)
        drawLine(c, Offset(w * 0.66f, h * 0.64f), Offset(w, h * 0.64f), 1.2f)
        drawRoundRect(c, Offset(w * 0.34f, h * 0.2f), Size(w * 0.32f, h * 0.6f), CornerRadius(h * 0.1f), style = androidx.compose.ui.graphics.drawscope.Stroke(width = 1.2f))
    }
}

@Composable
private fun BadgeMedal(name: String, color: Color, unlocked: Boolean, modifier: Modifier) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .background(if (unlocked) color.copy(alpha = 0.1f) else Amy.Surface)
            .border(1.dp, if (unlocked) color.copy(alpha = 0.55f) else Amy.StrokeSoft, RoundedCornerShape(12.dp))
            .padding(vertical = 8.dp, horizontal = 4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Canvas(modifier = Modifier.size(22.dp)) {
            val r = size.minDimension / 2f
            val cx = size.width / 2f
            val cy = size.height / 2f
            val hex = Path()
            for (i in 0 until 6) {
                val a = Math.toRadians((-90 + i * 60).toDouble())
                val x = cx + (r * Math.cos(a)).toFloat()
                val y = cy + (r * Math.sin(a)).toFloat()
                if (i == 0) hex.moveTo(x, y) else hex.lineTo(x, y)
            }
            hex.close()
            if (unlocked) {
                drawCircle(color.copy(alpha = 0.25f), r * 1.1f, Offset(cx, cy))
                drawPath(hex, color)
                val gem = Path().apply {
                    moveTo(cx, cy - r * 0.5f); lineTo(cx + r * 0.42f, cy); lineTo(cx, cy + r * 0.5f); lineTo(cx - r * 0.42f, cy); close()
                }
                drawPath(gem, Color(0x66FFFFFF))
            } else {
                drawPath(hex, Color(0xFF6C6187).t(), style = androidx.compose.ui.graphics.drawscope.Stroke(width = 2f))
            }
        }
        Text(name, color = if (unlocked) Amy.Text else Amy.TextDim, fontSize = 10.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
    }
}

// Logo do Amethyst: gema "glitch" (mesmo desenho do ícone do app, ic_launcher_foreground.xml).
// glitch = 1 desenha o logo final; valores maiores aumentam o deslocamento das faixas;
// offsets (5 valores, em unidades do ícone) somam um tremor extra por faixa, usado na abertura.
private val GemFacets: List<Pair<Color, FloatArray>> = listOf(
    Color(0xFFB48CFF).t() to floatArrayOf(30.0f, 44.0f, 43.4f, 30.0f, 49.2f, 44.0f),
    Color(0xFFE6D6FF).t() to floatArrayOf(43.4f, 30.0f, 64.6f, 30.0f, 58.8f, 44.0f, 49.2f, 44.0f),
    Color(0xFF9466F2).t() to floatArrayOf(64.6f, 30.0f, 78.0f, 44.0f, 58.8f, 44.0f),
    Color(0xFF7442DB).t() to floatArrayOf(30.0f, 44.0f, 49.2f, 44.0f, 54.0f, 80.0f),
    Color(0xFF5A2BBE).t() to floatArrayOf(49.2f, 44.0f, 58.8f, 44.0f, 54.0f, 80.0f),
    Color(0xFF3E1890).t() to floatArrayOf(58.8f, 44.0f, 78.0f, 44.0f, 54.0f, 80.0f)
)
// Faixas horizontais: topo, base, deslocamento da gema, deslocamento e cor do "fantasma" colorido.
private val GemBands = listOf(
    floatArrayOf(28f, 46f, 0f, 0f),
    floatArrayOf(46f, 52f, -5f, -7f),
    floatArrayOf(52f, 66f, 0f, 0f),
    floatArrayOf(66f, 71f, 4f, 6f),
    floatArrayOf(71f, 82f, 0f, 0f)
)
private val GemGhostColors = listOf(Color.Transparent, Color(0xFFFF4FD8), Color.Transparent, Color(0xFF38E1FF), Color.Transparent)

@Composable
fun AmethystGemIcon(modifier: Modifier, glitch: Float = 1f, offsets: FloatArray? = null) {
    Canvas(modifier = modifier) {
        // A gema ocupa x 30..78 e y 28..82 no ícone de 108; centraliza esse recorte no espaço disponível.
        val sc = minOf(size.width / 50f, size.height / 54f)
        val ox = size.width / 2f - 54f * sc
        val oy = size.height / 2f - 55f * sc
        fun facetPath(pts: FloatArray, dx: Float) = Path().apply {
            moveTo(ox + (pts[0] + dx) * sc, oy + pts[1] * sc)
            var i = 2
            while (i < pts.size) { lineTo(ox + (pts[i] + dx) * sc, oy + pts[i + 1] * sc); i += 2 }
            close()
        }
        GemBands.forEachIndexed { bi, b ->
            val extra = offsets?.getOrNull(bi) ?: 0f
            val gemDx = b[2] * glitch + extra
            val ghostDx = b[3] * glitch + extra * 1.4f
            val top = oy + b[0] * sc
            val bottom = oy + b[1] * sc
            drawContext.canvas.save()
            drawContext.canvas.clipRect(0f, top, size.width, bottom)
            val ghost = GemGhostColors[bi]
            if (ghost != Color.Transparent && ghostDx != 0f) {
                GemFacets.forEach { (_, pts) -> drawPath(facetPath(pts, ghostDx), ghost.t()) }
            }
            GemFacets.forEach { (c, pts) -> drawPath(facetPath(pts, gemDx), c.t()) }
            drawContext.canvas.restore()
        }
    }
}

@Composable
fun PixelAvatarCanvas(idx: Int, modifier: Modifier) {
    Canvas(modifier = modifier) {
        val u = size.width / 16f
        fun px(x: Int, y: Int, w: Int, h: Int, c: Color) =
            drawRect(c, Offset(x * u, y * u), Size(w * u, h * u))
        when (idx % 4) {
            0 -> {
                px(0, 0, 16, 16, Color(0xFF2D1F4D).t())
                px(4, 2, 8, 3, Color(0xFFFF5A76))
                px(3, 5, 10, 2, Color.White)
                px(4, 7, 8, 5, Color(0xFFFFD6A5))
                px(5, 8, 2, 2, Color(0xFF1A1230).t()); px(9, 8, 2, 2, Color(0xFF1A1230).t())
                px(4, 12, 8, 4, Color(0xFF38B6FF))
            }
            1 -> {
                px(0, 0, 16, 16, Color(0xFF162238))
                px(3, 3, 10, 8, Color(0xFF8F9BB3))
                px(4, 5, 8, 3, Color(0xFF120D1F).t())
                px(5, 6, 2, 1, Color(0xFF4FF08A)); px(9, 6, 2, 1, Color(0xFF4FF08A))
                px(7, 1, 2, 2, Color(0xFFFFD23F))
                px(4, 11, 8, 4, Color(0xFF5E6B85))
            }
            2 -> {
                px(0, 0, 16, 16, Color(0xFF1F1433).t())
                px(3, 4, 10, 10, Color(0xFFE2D9FF).t())
                px(5, 6, 2, 2, Color(0xFF1A1230).t()); px(9, 6, 2, 2, Color(0xFF1A1230).t())
                px(6, 10, 4, 1, Color(0xFFFF5A76))
            }
            else -> {
                px(0, 0, 16, 16, Color(0xFF1B1236).t())
                px(4, 2, 8, 12, Color(0xFF9A78E6).t())
                px(5, 3, 6, 4, Color(0xFF9BBC0F))
                px(5, 9, 2, 2, Color(0xFF1A1230).t())
                px(10, 9, 2, 2, Color(0xFFFF5A76))
            }
        }
    }
}

@Composable
private fun MetaStat(k: String, v: String) {
    Column {
        AmyLabel(k)
        Text(v, color = Amy.Text, fontSize = 12.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace, maxLines = 1)
    }
}

@Composable
private fun PlayerStat(value: String, label: String) {
    Column {
        Text(value, color = Amy.Text, fontSize = 15.sp, fontWeight = FontWeight.ExtraBold, fontFamily = FontFamily.Monospace, maxLines = 1)
        AmyLabel(label, Amy.TextDim)
    }
}

@Composable
private fun SettingsTabItem(number: Int, title: String, selected: Boolean, accent: Color, onClick: () -> Unit) {
    val bg by animateColorAsState(if (selected) accent.copy(alpha = 0.16f) else Color.Transparent, tween(200), label = "tabBg")
    val fg by animateColorAsState(if (selected) Amy.Text else Amy.TextDim, tween(200), label = "tabFg")
    val barH by animateDpAsState(if (selected) 14.dp else 0.dp, spring(dampingRatio = 0.6f, stiffness = 500f), label = "tabBar")
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .amyClick(pressedScale = 0.97f, onClick = onClick)
            .clip(RoundedCornerShape(10.dp))
            .background(bg)
            .padding(horizontal = 8.dp, vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Box(
            Modifier
                .width(3.dp)
                .height(barH)
                .clip(RoundedCornerShape(2.dp))
                .background(accent)
        )
        Text(
            String.format(Locale.US, "%02d", number),
            color = if (selected) accent else Amy.TextMute,
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            fontFamily = FontFamily.Monospace
        )
        Text(title, color = fg, fontSize = 13.sp, fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium, maxLines = 1)
    }
}

@Composable
private fun SetSectionHeader(title: String) {
    Row(
        modifier = Modifier.padding(start = 2.dp, top = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Box(
            Modifier
                .size(6.dp)
                .clip(RoundedCornerShape(2.dp))
                .background(Amy.Accent)
        )
        Text(
            title,
            color = Amy.AccentHi,
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 1.2.sp,
            fontFamily = FontFamily.Monospace
        )
    }
}

@Composable
private fun SetSectionCard(content: @Composable () -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .background(Amy.Surface)
            .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(14.dp))
    ) {
        content()
    }
}

@Composable
private fun SetDivider() {
    HorizontalDivider(color = Amy.Stroke.copy(alpha = 0.7f), thickness = 1.dp, modifier = Modifier.padding(horizontal = 14.dp))
}

@Composable
private fun SetPrefButton(title: String, subtitle: String? = null, danger: Boolean = false, onClick: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable { onClick() }
            .padding(horizontal = 14.dp, vertical = 12.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(
                title,
                color = if (danger) Amy.Danger else Amy.Text,
                fontSize = 13.sp,
                fontWeight = FontWeight.Medium
            )
            if (subtitle != null) {
                Text(subtitle, color = Amy.TextDim, fontSize = 11.sp)
            }
        }
        Text("›", color = Amy.TextMute, fontSize = 18.sp, fontWeight = FontWeight.Light)
    }
}

/** Aviso de não afiliação, mostrado em Configurações > Sistema e no README. */
const val NINTENDO_DISCLAIMER =
    "Este aplicativo não é afiliado, associado, autorizado ou endossado pela Nintendo Co., Ltd."

/** Linha só de texto (sem toque) para a seção de créditos e licenças. */
@Composable
private fun SetCreditRow(title: String, body: String) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(title, color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium)
        Text(body, color = Amy.TextDim, fontSize = 11.sp)
    }
}

@Composable
private fun SetSwitchRow(title: String, subtitle: String, checked: Boolean, onCheckedChange: (Boolean) -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable { onCheckedChange(!checked) }
            .padding(horizontal = 14.dp, vertical = 10.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Column(modifier = Modifier.weight(1f).padding(end = 12.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(title, color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium)
            Text(subtitle, color = Amy.TextDim, fontSize = 11.sp)
        }
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = Amy.Accent,
                checkedBorderColor = Amy.Accent,
                uncheckedThumbColor = Amy.TextDim,
                uncheckedTrackColor = Amy.SurfaceHi,
                uncheckedBorderColor = Amy.Stroke
            )
        )
    }
}

/** Escolha do tema do app: uma bolinha por cor, com o nome do tema escolhido. */
@Composable
private fun SetThemeRow(selected: Int, onSelect: (Int) -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp, vertical = 10.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("Tema do app", color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium, modifier = Modifier.weight(1f))
            Text(AmyTheme.all.getOrNull(selected)?.name ?: "", color = Amy.AccentHi, fontSize = 12.sp, fontWeight = FontWeight.Bold)
        }
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            AmyTheme.all.forEachIndexed { idx, _ ->
                val isSel = selected == idx
                val ring by animateColorAsState(if (isSel) Color.White else Color.Transparent, tween(200), label = "themeRing")
                val c = Color(0xFF9B6CFF).themedFor(idx)
                val deep = Color(0xFF4E2C9E).themedFor(idx)
                Box(
                    modifier = Modifier
                        .size(38.dp)
                        .border(2.dp, ring, CircleShape)
                        .padding(4.dp)
                        .clip(CircleShape)
                        .background(Brush.linearGradient(listOf(c, deep)))
                        .clickable { onSelect(idx) },
                    contentAlignment = Alignment.Center
                ) {
                    if (isSel) Text("✓", color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Bold)
                }
            }
        }
    }
}

@Composable
private fun SetChoiceRow(label: String, options: List<String>, selected: Int, onSelect: (Int) -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp, vertical = 10.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Text(label, color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(10.dp))
                .background(Amy.Bg)
                .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(10.dp))
                .padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp)
        ) {
            options.forEachIndexed { idx, opt ->
                val isSel = selected == idx
                val bg by animateColorAsState(if (isSel) Amy.Accent else Color.Transparent, tween(200), label = "choiceBg")
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(8.dp))
                        .background(bg)
                        .clickable { onSelect(idx) }
                        .padding(vertical = 7.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        opt,
                        color = if (isSel) Color.White else Amy.TextDim,
                        fontSize = 11.sp,
                        fontWeight = if (isSel) FontWeight.Bold else FontWeight.Normal,
                        maxLines = 1
                    )
                }
            }
        }
    }
}

@Composable
private fun SetSliderPref(label: String, valueText: String, value: Float, range: ClosedFloatingPointRange<Float>, onChange: (Float) -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 14.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(label, color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium)
            Text(valueText, color = Amy.AccentHi, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, fontFamily = FontFamily.Monospace)
        }
        Slider(
            value = value,
            onValueChange = onChange,
            valueRange = range,
            modifier = Modifier.fillMaxWidth(),
            colors = SliderDefaults.colors(
                thumbColor = Amy.AccentHi,
                activeTrackColor = Amy.Accent,
                inactiveTrackColor = Amy.SurfaceHi
            )
        )
    }
}

@Composable
private fun SetActionBtn(text: String, modifier: Modifier, onClick: () -> Unit) {
    Box(
        modifier = modifier
            .amyClick(pressedScale = 0.96f, onClick = onClick)
            .clip(RoundedCornerShape(10.dp))
            .background(Amy.SurfaceHi)
            .border(1.dp, Amy.StrokeSoft, RoundedCornerShape(10.dp))
            .padding(horizontal = 12.dp, vertical = 10.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(text, color = Amy.Text, fontWeight = FontWeight.SemiBold, fontSize = 12.sp, maxLines = 1)
    }
}

/** 16384 KB vira "16 MB"; ROMs menores ficam em KB. */
private fun formatRomSize(bytes: Int): String {
    val kb = (bytes / 1024).coerceAtLeast(1)
    return if (kb >= 1024) {
        val mb = kb / 1024f
        if (kb % 1024 == 0) "${kb / 1024} MB" else String.format(Locale.US, "%.1f MB", mb)
    } else "$kb KB"
}
