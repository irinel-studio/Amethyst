package com.irinelstudio.amethyst

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.LruCache
import java.util.Locale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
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
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.io.File

private val BgDark = Color(0xFF07050D)
private val AccPurple = Color(0xFF7A55C4)
private val AccLight = Color(0xFFA283EE)
private val GbColor = Color(0xFF9BBC0F)
private val GbcColor = Color(0xFFA283EE)
private val GbaColor = Color(0xFF63B3ED)

private object CoverBmpCache {
    val lru = LruCache<String, ImageBitmap>(36)
}

@Composable
fun rememberDiskBitmap(path: String): ImageBitmap? {
    val cached = remember(path) { if (path.isEmpty()) null else CoverBmpCache.lru.get(path) }
    val state by produceState(initialValue = cached, key1 = path) {
        if (path.isEmpty()) {
            value = null
        } else {
            val hit = CoverBmpCache.lru.get(path)
            if (hit != null) {
                value = hit
            } else {
                value = withContext(Dispatchers.IO) {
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
        }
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
    val bgBitmap = activeGame?.let { if (!hubMode) rememberDiskBitmap(it.coverPath) else null }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(BgDark)
    ) {
        // Ambient cover backdrop (usa alpha nativo do Image sem FBO offscreen full-screen na GPU Mali)
        if (bgBitmap != null) {
            Image(
                bitmap = bgBitmap,
                contentDescription = null,
                contentScale = ContentScale.Crop,
                alpha = 0.32f,
                modifier = Modifier.fillMaxSize()
            )
        }
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(listOf(Color(0xD807050D), Color(0x8807050D), Color(0xF507050D)))
                )
        )

        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(horizontal = 18.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            // Top bar
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    AmethystGemIcon(Modifier.size(26.dp))
                    Text(
                        "Amethyst",
                        color = Color(0xFFD9C4FF),
                        fontSize = 20.sp,
                        fontWeight = FontWeight.ExtraBold,
                        fontFamily = FontFamily.Monospace
                    )
                }

                Row(
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    // Profile button
                    val profPhoto = rememberDiskBitmap(profile.photoPath)
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(12.dp))
                            .background(Color(0x24FFFFFF))
                            .clickable { onOpenProfile() }
                            .padding(start = 5.dp, end = 10.dp, top = 5.dp, bottom = 5.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Box(
                            modifier = Modifier
                                .size(24.dp)
                                .clip(RoundedCornerShape(7.dp))
                                .background(Color(0xFF34285A))
                                .border(1.dp, Color(0x44FFFFFF), RoundedCornerShape(7.dp)),
                            contentAlignment = Alignment.Center
                        ) {
                            if (profPhoto != null) {
                                Image(profPhoto, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                            } else {
                                PixelAvatarCanvas(profile.av, Modifier.fillMaxSize())
                            }
                        }
                        Text(
                            profile.name,
                            color = Color.White,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1
                        )
                    }

                    if (!hubMode) {
                        TopPillBtn(if (gridView) "Carrossel" else "Grade", onClick = onToggleGrid)
                    }
                    TopPillBtn("Configurações", onClick = onOpenSettings)
                }
            }

            AnimatedContent(
                targetState = hubMode,
                transitionSpec = { (fadeIn(tween(220)) + scaleIn(initialScale = 0.96f)) togetherWith fadeOut(tween(160)) },
                label = "hubSwitch",
                modifier = Modifier.weight(1f)
            ) { isHub ->
                if (isHub) {
                    ConsoleHubView(
                        games = games,
                        quickResume = settings.quickResumeHub,
                        onSelectConsole = onSelectConsole,
                        onQuickResume = onLaunchGame
                    )
                } else {
                    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
                        val isCompactHeight = maxHeight < 500.dp
                        Column(
                            modifier = if (isCompactHeight) Modifier.fillMaxSize().verticalScroll(rememberScrollState()) else Modifier.fillMaxSize(),
                            verticalArrangement = Arrangement.spacedBy(if (isCompactHeight) 8.dp else 10.dp)
                        ) {
                        // Daijisho platform strip
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .horizontalScroll(rememberScrollState()),
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            val gbCount = games.count { it.sys == "gb" }
                            val gbcCount = games.count { it.sys == "gbc" }
                            val gbaCount = games.count { it.sys == "gba" }
                            ChipBtn("‹ Consoles", null, false, Color.White, onOpenHub)
                            ChipBtn("Todos", games.size, sysFilter == "*", Color.White) { onSelectConsole("*") }
                            if (gbaCount > 0 || sysFilter == "gba") {
                                ChipBtn("Game Boy Advance", gbaCount, sysFilter == "gba", GbaColor) { onSelectConsole("gba") }
                            }
                            if (gbcCount > 0 || sysFilter == "gbc") {
                                ChipBtn("Game Boy Color", gbcCount, sysFilter == "gbc", GbcColor) { onSelectConsole("gbc") }
                            }
                            if (gbCount > 0 || sysFilter == "gb") {
                                ChipBtn("Game Boy", gbCount, sysFilter == "gb", GbColor) { onSelectConsole("gb") }
                            }
                        }

                        // Library search/fav/sort bar
                        if (games.isNotEmpty()) {
                            val sortNames = listOf("Recentes", "A–Z", "Mais jogados", "Nota")
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Box(
                                    modifier = Modifier
                                        .weight(1f)
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(Color(0xB8140F23))
                                        .border(1.dp, Color(0x28FFFFFF), RoundedCornerShape(10.dp))
                                        .padding(horizontal = 10.dp, vertical = 7.dp)
                                ) {
                                    if (search.isEmpty()) {
                                        Text("Buscar jogo...", color = Color(0xFF9A8EC2), fontSize = 12.sp)
                                    }
                                    BasicTextField(
                                        value = search,
                                        onValueChange = { search = it },
                                        singleLine = true,
                                        textStyle = TextStyle(color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.SemiBold),
                                        cursorBrush = SolidColor(AccLight),
                                        modifier = Modifier.fillMaxWidth()
                                    )
                                }
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(if (favOnly) Color(0xFFFFD23F) else Color(0xB8140F23))
                                        .border(1.dp, Color(0x28FFFFFF), RoundedCornerShape(10.dp))
                                        .clickable { favOnly = !favOnly }
                                        .padding(horizontal = 10.dp, vertical = 7.dp)
                                ) {
                                    Text(
                                        "★ Fav",
                                        color = if (favOnly) Color(0xFF120D1F) else Color(0xFFCFC4F0),
                                        fontSize = 12.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(if (saveOnly) Color(0xFF4FF08A) else Color(0xB8140F23))
                                        .border(1.dp, Color(0x28FFFFFF), RoundedCornerShape(10.dp))
                                        .clickable { saveOnly = !saveOnly }
                                        .padding(horizontal = 10.dp, vertical = 7.dp)
                                ) {
                                    Text(
                                        "Save",
                                        color = if (saveOnly) Color(0xFF120D1F) else Color(0xFFCFC4F0),
                                        fontSize = 12.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(Color(0xB8140F23))
                                        .border(1.dp, Color(0x28FFFFFF), RoundedCornerShape(10.dp))
                                        .clickable { sortMode = (sortMode + 1) % 4 }
                                        .padding(horizontal = 10.dp, vertical = 7.dp)
                                ) {
                                    Text(
                                        "⇅ ${sortNames[sortMode]}",
                                        color = Color(0xFFCFC4F0),
                                        fontSize = 12.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                            }
                        }

                        if (activeGame == null) {
                            Box(
                                modifier = Modifier
                                    .fillMaxSize()
                                    .border(2.dp, Color(0xFF4B3A78), RoundedCornerShape(16.dp))
                                    .clickable { onOpenSettings() }
                                    .padding(24.dp),
                                contentAlignment = Alignment.Center
                            ) {
                                Text(
                                    if (games.isEmpty()) "Nenhum jogo aqui ainda.\nToque em ⚙ Config → Sistema → Adicionar pasta de ROMs."
                                    else "Nenhum jogo encontrado com esse filtro.",
                                    color = Color(0xFFCFC4F0),
                                    fontSize = 14.sp,
                                    fontWeight = FontWeight.Bold
                                )
                            }
                        } else {
                            // Hero details
                            val sysCol = when (activeGame.sys) {
                                "gba" -> GbaColor
                                "gbc" -> GbcColor
                                else -> GbColor
                            }
                            val heroBmp = rememberDiskBitmap(activeGame.coverPath)
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Column(
                                    modifier = Modifier.weight(1f).padding(end = 12.dp),
                                    verticalArrangement = Arrangement.spacedBy(5.dp)
                                ) {
                                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                        Text(
                                            when (activeGame.sys) {
                                                "gba" -> "GAME BOY ADVANCE"
                                                "gbc" -> "GAME BOY COLOR"
                                                else -> "GAME BOY"
                                            },
                                            color = Color(0xFF120D1F),
                                            fontSize = 10.sp,
                                            fontWeight = FontWeight.ExtraBold,
                                            modifier = Modifier
                                                .background(sysCol, RoundedCornerShape(6.dp))
                                                .padding(horizontal = 8.dp, vertical = 2.dp)
                                        )
                                        if (activeGame.rating.isNotEmpty()) {
                                            Text(
                                                "★ ${activeGame.rating}",
                                                color = Color(0xFFFFD23F),
                                                fontSize = 10.sp,
                                                fontWeight = FontWeight.ExtraBold,
                                                modifier = Modifier
                                                    .background(Color(0x2EFFD23F), RoundedCornerShape(6.dp))
                                                    .padding(horizontal = 7.dp, vertical = 2.dp)
                                            )
                                        }
                                    }

                                    Text(
                                        activeGame.title,
                                        color = Color.White,
                                        fontSize = 24.sp,
                                        fontWeight = FontWeight.ExtraBold,
                                        maxLines = 2,
                                        overflow = TextOverflow.Ellipsis
                                    )

                                    if (activeGame.desc.isNotEmpty()) {
                                        Text(
                                            activeGame.desc,
                                            color = Color(0xFFCFC4F0),
                                            fontSize = 12.sp,
                                            maxLines = 2,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                    }

                                    val savSz = remember(activeGame.sramKey, saveRefresh) { storage.sramSizeBytes(activeGame.sramKey) }
                                    Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                                        if (activeGame.year.isNotEmpty()) MetaStat("ANO", activeGame.year)
                                        MetaStat("TEMPO", formatPlaytime(activeGame.playedMs))
                                        MetaStat("ROM", "${activeGame.size / 1024} KB")
                                        if (savSz > 0L) MetaStat("SAVE", "${(savSz / 1024).coerceAtLeast(1)} KB")
                                    }

                                    Row(
                                        modifier = Modifier.horizontalScroll(rememberScrollState()),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                                    ) {
                                        Button(
                                            onClick = { onLaunchGame(activeGame) },
                                            colors = ButtonDefaults.buttonColors(containerColor = Color.White, contentColor = Color(0xFF1A1230)),
                                            contentPadding = PaddingValues(horizontal = 18.dp, vertical = 6.dp),
                                            shape = RoundedCornerShape(999.dp)
                                        ) {
                                            Text("Jogar", fontWeight = FontWeight.ExtraBold, fontSize = 13.sp)
                                        }
                                        ActionChipBtn(if (activeGame.fav) "Favorito" else "Favoritar", activeGame.fav) {
                                            onToggleFav(activeGame)
                                        }
                                        ActionChipBtn("Capa", false) { onRefreshMeta(activeGame) }
                                        if (savSz > 0L) {
                                            ActionChipBtn("Limpar Save", false) {
                                                storage.deleteSram(activeGame.sramKey)
                                                saveRefresh++
                                            }
                                        }
                                        val asking = confirmDeleteId == activeGame.id
                                        ActionChipBtn(if (asking) "Confirmar?" else "Apagar", false, asking) {
                                            if (asking) {
                                                confirmDeleteId = null
                                                onDeleteGame(activeGame)
                                            } else {
                                                confirmDeleteId = activeGame.id
                                            }
                                        }
                                    }
                                }

                                Box(
                                    modifier = Modifier
                                        .size(110.dp)
                                        .clip(RoundedCornerShape(14.dp))
                                        .background(Color(0xFF19122B))
                                        .border(2.dp, sysCol, RoundedCornerShape(14.dp)),
                                    contentAlignment = Alignment.Center
                                ) {
                                    if (heroBmp != null) {
                                        Image(heroBmp, null, contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize())
                                    } else {
                                        Text(activeGame.sys.uppercase(), color = Color(0x77FFFFFF), fontWeight = FontWeight.Bold)
                                    }
                                }
                            }

                            // Games Carousel / Grid
                            AnimatedContent(
                                targetState = gridView,
                                transitionSpec = { fadeIn(tween(200)) togetherWith fadeOut(tween(150)) },
                                label = "gridSwitch",
                                modifier = if (isCompactHeight) Modifier.fillMaxWidth() else Modifier.weight(1f).fillMaxWidth()
                            ) { isGrid ->
                            if (isGrid) {
                                LazyVerticalGrid(
                                    columns = GridCells.Adaptive(124.dp),
                                    modifier = if (isCompactHeight) Modifier.fillMaxWidth().heightIn(min = 220.dp, max = 360.dp) else Modifier.fillMaxSize(),
                                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    verticalArrangement = Arrangement.spacedBy(10.dp)
                                ) {
                                    items(filtered, key = { it.id }) { g ->
                                        GameCard(g, g.id == activeGame.id, Modifier.fillMaxWidth().aspectRatio(1f)) {
                                            if (g.id == activeGame.id) onLaunchGame(g) else onSelectGame(g)
                                        }
                                    }
                                }
                            } else {
                                LazyRow(
                                    modifier = if (isCompactHeight) Modifier.fillMaxWidth().height(164.dp) else Modifier.fillMaxSize(),
                                    contentPadding = PaddingValues(horizontal = 4.dp),
                                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    items(filtered, key = { it.id }) { g ->
                                        GameCard(
                                            g,
                                            g.id == activeGame.id,
                                            if (isCompactHeight) Modifier.fillMaxHeight().aspectRatio(1f)
                                            else Modifier.fillMaxHeight(0.94f).heightIn(min = 132.dp, max = 240.dp).aspectRatio(1f)
                                        ) {
                                            if (g.id == activeGame.id) onLaunchGame(g) else onSelectGame(g)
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
        }
    }
}

@Composable
private fun ConsoleHubView(
    games: List<GameMeta>,
    quickResume: Boolean,
    onSelectConsole: (String) -> Unit,
    onQuickResume: (GameMeta) -> Unit
) {
    val gbaGames = remember(games) { games.filter { it.sys == "gba" } }
    val gbcGames = remember(games) { games.filter { it.sys == "gbc" } }
    val gbGames = remember(games) { games.filter { it.sys == "gb" } }
    val gbaCount = gbaGames.size
    val gbcCount = gbcGames.size
    val gbCount = gbGames.size
    val gbaMs = remember(gbaGames) { gbaGames.sumOf { it.playedMs } }
    val gbcMs = remember(gbcGames) { gbcGames.sumOf { it.playedMs } }
    val gbMs = remember(gbGames) { gbGames.sumOf { it.playedMs } }
    val lastGame = remember(games) { games.maxByOrNull { it.date } }
    val inf = rememberInfiniteTransition(label = "hubFloat")
    val dy by inf.animateFloat(
        initialValue = -4f,
        targetValue = 4f,
        animationSpec = infiniteRepeatable(tween(1800), RepeatMode.Reverse),
        label = "dy"
    )

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val isPortrait = maxWidth < maxHeight || maxWidth < 540.dp
        Column(
            modifier = Modifier
                .fillMaxSize()
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(14.dp, Alignment.CenterVertically),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            if (quickResume && lastGame != null) {
                Row(
                    modifier = Modifier
                        .widthIn(max = 660.dp)
                        .fillMaxWidth(0.95f)
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color(0xFF1A1626))
                        .border(1.dp, Color(0xFF3A3154), RoundedCornerShape(14.dp))
                        .clickable { onQuickResume(lastGame) }
                        .padding(horizontal = 16.dp, vertical = 12.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text("CONTINUAR SESSÃO", color = Color(0xFF9F8CE8), fontSize = 10.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.8.sp)
                        Text(lastGame.title, color = Color.White, fontSize = 15.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                    Text(
                        "Retomar",
                        color = Color(0xFF120D1F),
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.background(Color(0xFF4FF08A), RoundedCornerShape(8.dp)).padding(horizontal = 14.dp, vertical = 6.dp)
                    )
                }
            }

            if (isPortrait) {
                Column(
                    modifier = Modifier.fillMaxWidth(0.95f),
                    verticalArrangement = Arrangement.spacedBy(14.dp),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    ConsoleCard("gba", "GBA", "Game Boy Advance", gbaCount, gbaMs, GbaColor, -dy, fillWidth = true) { onSelectConsole("gba") }
                    ConsoleCard("gbc", "GBC", "Game Boy Color", gbcCount, gbcMs, GbcColor, dy, fillWidth = true) { onSelectConsole("gbc") }
                    ConsoleCard("gb", "GB", "Game Boy", gbCount, gbMs, GbColor, -dy, fillWidth = true) { onSelectConsole("gb") }
                }
            } else {
                Row(
                    modifier = Modifier.horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(18.dp, Alignment.CenterHorizontally),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    ConsoleCard("gba", "GBA", "Game Boy Advance", gbaCount, gbaMs, GbaColor, -dy, fillWidth = false) { onSelectConsole("gba") }
                    ConsoleCard("gbc", "GBC", "Game Boy Color", gbcCount, gbcMs, GbcColor, dy, fillWidth = false) { onSelectConsole("gbc") }
                    ConsoleCard("gb", "GB", "Game Boy", gbCount, gbMs, GbColor, -dy, fillWidth = false) { onSelectConsole("gb") }
                }
            }
        }
    }
}

@Composable
private fun ConsoleCard(
    sys: String,
    tag: String,
    name: String,
    count: Int,
    playedMs: Long,
    accent: Color,
    floatY: Float,
    fillWidth: Boolean,
    onClick: () -> Unit
) {
    Row(
        modifier = (if (fillWidth) Modifier.fillMaxWidth() else Modifier.widthIn(min = 240.dp, max = 320.dp))
            .clip(RoundedCornerShape(18.dp))
            .background(Brush.linearGradient(listOf(Color(0xFF211A36), Color(0xFF141021))))
            .border(1.dp, accent.copy(alpha = 0.55f), RoundedCornerShape(18.dp))
            .clickable { onClick() }
            .padding(18.dp),
        horizontalArrangement = Arrangement.spacedBy(16.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        ConsoleIllustration(sys, Modifier.size(64.dp, 94.dp).graphicsLayer { translationY = floatY })
        Column(modifier = Modifier.weight(1f, fill = fillWidth), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(tag, color = accent, fontSize = 11.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.6.sp)
            Text(name, color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.Bold)
            val sub = if (count > 0) "$count ${if (count == 1) "jogo" else "jogos"} · ${formatPlaytime(playedMs)}" else "Nenhuma ROM importada"
            Text(
                sub,
                color = Color(0xFFB5AACF),
                fontSize = 12.sp
            )
            Spacer(Modifier.height(4.dp))
            Text(
                "Abrir biblioteca",
                color = Color(0xFF120D1F),
                fontSize = 11.sp,
                fontWeight = FontWeight.Bold,
                modifier = Modifier
                    .background(accent, RoundedCornerShape(8.dp))
                    .padding(horizontal = 12.dp, vertical = 5.dp)
            )
        }
    }
}

@Composable
private fun ConsoleIllustration(sys: String, modifier: Modifier) {
    val isC = sys == "gbc"
    Canvas(modifier = modifier) {
        val w = size.width
        val h = size.height
        val body = if (isC) Color(0xFF6D44B8) else Color(0xFFB7B4C2)
        val scr = if (isC) Color(0xFF7EE8FA) else Color(0xFF9BBC0F)
        val btn = if (isC) Color(0xFFFF477E) else Color(0xFFA62666)
        drawRoundRect(body, Offset(w * 0.06f, h * 0.03f), Size(w * 0.88f, h * 0.94f), CornerRadius(w * 0.14f))
        drawRoundRect(Color(0xFF241E33), Offset(w * 0.15f, h * 0.10f), Size(w * 0.70f, h * 0.39f), CornerRadius(w * 0.07f))
        drawRoundRect(scr, Offset(w * 0.24f, h * 0.14f), Size(w * 0.52f, h * 0.27f), CornerRadius(w * 0.03f))
        drawRect(Color(0xFF231D32), Offset(w * 0.23f, h * 0.60f), Size(w * 0.09f, h * 0.17f))
        drawRect(Color(0xFF231D32), Offset(w * 0.16f, h * 0.65f), Size(w * 0.24f, h * 0.06f))
        drawCircle(btn, w * 0.065f, Offset(w * 0.74f, h * 0.64f))
        drawCircle(btn, w * 0.065f, Offset(w * 0.61f, h * 0.72f))
    }
}

@Composable
private fun GameCard(game: GameMeta, selected: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val bmp = rememberDiskBitmap(game.coverPath)
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(14.dp))
            .border(
                width = if (selected) 2.5.dp else 1.dp,
                color = if (selected) Color.White else Color(0x28FFFFFF),
                shape = RoundedCornerShape(14.dp)
            )
            .background(Color(0xFF19122B))
            .clickable { onClick() }
    ) {
        if (bmp != null) {
            Image(bmp, null, contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize())
        } else {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Brush.linearGradient(listOf(Color(0xFF6B47B5), Color(0xFF2A1D4D))))
                    .padding(10.dp),
                contentAlignment = Alignment.BottomStart
            ) {
                Text(game.title, color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold, maxLines = 2)
            }
        }
        val badge = (if (game.fav) "★ " else "") + game.sys.uppercase() + (if (game.rating.isNotEmpty()) " · ★${game.rating}" else "")
        Text(
            badge,
            color = Color.White,
            fontSize = 9.sp,
            fontWeight = FontWeight.ExtraBold,
            modifier = Modifier
                .align(Alignment.TopStart)
                .padding(6.dp)
                .background(Color(0x99000000), RoundedCornerShape(999.dp))
                .padding(horizontal = 7.dp, vertical = 2.dp)
        )
    }
}

@Composable
fun SettingsModal(
    inGame: Boolean,
    fastForward: Boolean,
    slowMotion: Boolean,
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
    val accentHex = when (settings.themeId) {
        1 -> Color(0xFF6B7280)
        2 -> Color(0xFF5468E7)
        3 -> Color(0xFF2FA875)
        else -> Color(0xFF9A78E6)
    }

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xE60B0A0F))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        val isWide = maxWidth >= 600.dp
        Column(
            modifier = (if (isWide) Modifier.widthIn(max = 660.dp).fillMaxWidth(0.92f).fillMaxHeight(0.92f).clip(RoundedCornerShape(16.dp)).border(1.dp, Color(0xFF2B2838), RoundedCornerShape(16.dp))
            else Modifier.fillMaxSize())
                .background(Color(0xFF101015))
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
        ) {
            // Native-style Top App Bar
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(Color(0xFF16151E))
                    .padding(horizontal = 18.dp, vertical = 14.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column {
                    Text(
                        if (inGame) (activeGame?.title ?: "Jogo em execução") else "Configurações",
                        color = Color.White,
                        fontSize = 17.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    if (inGame) {
                        Text(
                            "Sessão: $sessionDurationText · $fpsText FPS",
                            color = Color(0xFF9C98AE),
                            fontSize = 11.sp
                        )
                    }
                }
                Text(
                    if (inGame) "Retomar" else "Fechar",
                    color = Color(0xFFBFA8FF),
                    fontSize = 13.sp,
                    fontWeight = FontWeight.SemiBold,
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(Color(0xFF242130))
                        .clickable { onClose() }
                        .padding(horizontal = 14.dp, vertical = 7.dp)
                )
            }

            // Per-emulator profile selector (GB / GBC / GBA)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(Color(0xFF13121A))
                    .padding(horizontal = 14.dp, vertical = 8.dp),
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("Perfil:", color = Color(0xFF8E8A9E), fontSize = 11.sp, fontWeight = FontWeight.Medium)
                listOf("gb" to "Game Boy", "gbc" to "GB Color", "gba" to "GB Advance").forEach { (id, lbl) ->
                    val sel = settingsSys == id
                    val col = when (id) { "gba" -> GbaColor; "gbc" -> GbcColor; else -> GbColor }
                    Text(
                        lbl,
                        color = if (sel) Color(0xFF120D1F) else Color(0xFFCFC4F0),
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (sel) col else Color(0xFF1F1D2B))
                            .clickable(enabled = !inGame) { onSelectSettingsSys(id) }
                            .padding(horizontal = 10.dp, vertical = 4.dp)
                    )
                }
            }

            // Clean Tab Strip with underline indicator
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(Color(0xFF16151E))
                    .padding(horizontal = 12.dp),
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                tabs.forEach { t ->
                    val sel = tab == t
                    Column(
                        modifier = Modifier
                            .weight(1f)
                            .clickable { tab = t }
                            .padding(top = 8.dp),
                        horizontalAlignment = Alignment.CenterHorizontally
                    ) {
                        Text(
                            t,
                            color = if (sel) Color.White else Color(0xFF8E8A9E),
                            fontSize = 12.sp,
                            fontWeight = if (sel) FontWeight.SemiBold else FontWeight.Medium,
                            maxLines = 1
                        )
                        Spacer(Modifier.height(8.dp))
                        Box(
                            modifier = Modifier
                                .fillMaxWidth(0.75f)
                                .height(2.5.dp)
                                .background(if (sel) Color(0xFF9A78E6) else Color.Transparent, RoundedCornerShape(2.dp))
                        )
                    }
                }
            }
            HorizontalDivider(color = Color(0xFF252330), thickness = 1.dp)

            AnimatedContent(
                targetState = tab,
                transitionSpec = { fadeIn(tween(180)) togetherWith fadeOut(tween(130)) },
                label = "settingsTab",
                modifier = Modifier.weight(1f)
            ) { curTab ->
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 16.dp, vertical = 14.dp),
                verticalArrangement = Arrangement.spacedBy(14.dp)
            ) {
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
                                            .background(if (activeSlot == slot) Color(0xFF2C2640) else Color(0xFF13121A))
                                            .border(1.dp, if (activeSlot == slot) Color(0xFF9A78E6) else Color(0xFF2A2736), RoundedCornerShape(8.dp))
                                            .clickable { onSelectSlot(slot) }
                                            .padding(6.dp),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                        verticalArrangement = Arrangement.spacedBy(4.dp)
                                    ) {
                                        Box(
                                            modifier = Modifier.fillMaxWidth().height(46.dp).clip(RoundedCornerShape(4.dp)).background(Color(0xFF0B0A10)),
                                            contentAlignment = Alignment.Center
                                        ) {
                                            if (thumbBmp != null) {
                                                Image(thumbBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                                            } else {
                                                Text(if (hasSt) "Salvo" else "Vazio", color = Color(0xFF7D7990), fontSize = 10.sp)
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
                            if (settingsSys != "gba") {
                                SetDivider()
                                SetPrefButton("Alternar paleta DMG", "Trocar esquema de cores do Game Boy clássico", onClick = {
                                    onUpdateSettings(settings.copy(pal = (settings.pal + 1) % 5))
                                })
                            }
                        }

                        if (settingsSys != "gba") {
                            SetSectionHeader("LINK CABLE LOCAL (TRADE POKÉMON)")
                        SetSectionCard {
                            if (!linkActive) {
                                SetPrefButton(
                                    if (showLinkPicker) "Fechar lista de jogos" else "Conectar 2º jogo (Link Local)",
                                    "Abre 2 consoles ligados via cabo serial (Red/Blue/GBC)",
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
                            SetSectionHeader(if (activeGame.sys == "gba") "CHEATS (GAMESHARK / CODEBREAKER / AR)" else "CHEATS (GAMESHARK / GAMEGENIE)")
                            SetSectionCard {
                                Column(modifier = Modifier.padding(12.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                                        BasicTextField(
                                            value = cheatInput,
                                            onValueChange = { cheatInput = it.uppercase() },
                                            singleLine = false,
                                            maxLines = 4,
                                            textStyle = TextStyle(color = Color.White, fontSize = 12.sp, fontFamily = FontFamily.Monospace),
                                            cursorBrush = SolidColor(Color(0xFF9A78E6)),
                                            modifier = Modifier
                                                .weight(1f)
                                                .background(Color(0xFF111018), RoundedCornerShape(8.dp))
                                                .border(1.dp, Color(0xFF2D2A3A), RoundedCornerShape(8.dp))
                                                .padding(horizontal = 10.dp, vertical = 9.dp),
                                            decorationBox = { inner ->
                                                if (cheatInput.isEmpty()) {
                                                    val hint = if (activeGame.sys == "gba") "Ex: 82025840 0044 ou XXXXXXXX YYYYYYYY" else "Ex: 010FF6C5 ou XXX-YYY-ZZZ"
                                                    Text(hint, color = Color(0xFF6E6A80), fontSize = 11.sp)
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
                                                .background(Color(0xFF6B47B5))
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
                                            modifier = Modifier.fillMaxWidth().background(Color(0xFF13121A), RoundedCornerShape(8.dp)).padding(horizontal = 10.dp, vertical = 7.dp),
                                            horizontalArrangement = Arrangement.SpaceBetween,
                                            verticalAlignment = Alignment.CenterVertically
                                        ) {
                                            Text(code, color = Color(0xFFD5C4FF), fontFamily = FontFamily.Monospace, fontSize = 12.sp)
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
                                    cursorBrush = SolidColor(Color(0xFF9A78E6)),
                                    modifier = Modifier.fillMaxWidth().padding(12.dp),
                                    decorationBox = { inner ->
                                        if (notesDraft.isEmpty()) Text("Anote senhas, objetivos ou onde parou...", color = Color(0xFF6E6A80), fontSize = 12.sp)
                                        inner()
                                    }
                                )
                            }
                        }

                        val romKb = (cartInfo.getOrNull(3) ?: 0) / 1024
                        val sramKb = (cartInfo.getOrNull(4) ?: 0) / 1024
                        val cartDesc = if (activeGame?.sys == "gba" || (cartInfo.getOrNull(2) ?: 0) == 2) {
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
                                color = Color(0xFF9C98AE),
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
                            SetChoiceRow("Estilo dos botões", listOf("3D Clássico", "Simples (My Boy)"), settings.btnStyle) { onUpdateSettings(settings.copy(btnStyle = it)) }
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
                                            .background(if (active) Color(0xFF6B47B5) else Color(0xFF262333))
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
                            SetChoiceRow("Filtro", listOf("Pixelado", "Suave"), settings.lin) { onUpdateSettings(settings.copy(lin = it)) }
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
                            if (settingsSys != "gba") {
                                SetDivider()
                                SetChoiceRow("Paleta GB", listOf("Verde", "Cinza", "Âmbar", "Contraste", "Custom"), settings.pal) { onUpdateSettings(settings.copy(pal = it)) }
                            }
                            if (settingsSys != "gba" && settings.pal == 4) {
                                SetDivider()
                                val presets = listOf(0xFF9BBC0FL, 0xFF8BAC0FL, 0xFF306230L, 0xFF0F380FL, 0xFFE6D6FFL, 0xFF9A78E6L, 0xFF4B327EL, 0xFF18102CL, 0xFFFFFFFFL, 0xFFFFB86CL, 0xFF8F3D00L, 0xFF220B00L)
                                Row(
                                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    modifier = Modifier.padding(12.dp)
                                ) {
                                    Text("Toque para trocar cores:", color = Color(0xFF9C98AE), fontSize = 12.sp, modifier = Modifier.weight(1f))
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
                            SetPrefButton("Adicionar pasta de ROMs", "Importa .gb, .gbc e .gba (inclusive .zip)", onClick = onPickFolder)
                            SetDivider()
                            SetPrefButton("Adicionar arquivo ROM", "Selecionar arquivos individuais (.gb, .gbc, .zip)", onClick = onPickFiles)
                            if (settingsSys != "gba") {
                                SetDivider()
                                SetChoiceRow("Modelo de hardware", listOf("Auto", "DMG", "CGB"), settings.sysm) { onUpdateSettings(settings.copy(sysm = it)) }
                                SetDivider()
                                SetSwitchRow("Logo inicial GB/GBC", "Simular boot ROM ao iniciar", settings.gbBootRom) { onUpdateSettings(settings.copy(gbBootRom = it)) }
                                SetDivider()
                                SetSwitchRow("Colorizar jogos DMG", "Aplica paleta colorida automática", settings.gbColorizeDmg) { onUpdateSettings(settings.copy(gbColorizeDmg = it)) }
                            } else {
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
                            if (settingsSys != "gba") {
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
                            SetChoiceRow("Tema de destaque", listOf("Ametista", "Grafite", "Índigo", "Esmeralda"), settings.themeId) { onUpdateSettings(settings.copy(themeId = it)) }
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
                                color = Color(0xFF9C98AE),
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
                                        Text("Nenhum evento registrado ainda.", color = Color(0xFF7D7990), fontSize = 11.sp)
                                    } else {
                                        items.forEach { e ->
                                            val col = when (e.level) {
                                                "ERROR" -> Color(0xFFFF6B84)
                                                "WARN" -> Color(0xFFFFD23F)
                                                else -> Color(0xFFB5AACF)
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
    onClose: () -> Unit
) {
    val totMs = remember(games) { games.sumOf { it.playedMs } }
    val mins = totMs / 60000L
    val lv = (1 + (mins / 10).toInt() + games.size).coerceAtMost(99)
    val xpPct = ((mins % 10) / 10f).coerceIn(0.08f, 1f)
    val rank = when {
        lv >= 40 -> "Lenda Retrô"
        lv >= 20 -> "Mestre 8-Bit"
        lv >= 8 -> "Explorador"
        else -> "Novato"
    }
    val byTime = remember(games) { games.sortedByDescending { it.playedMs } }
    val favG = byTime.firstOrNull()
    val photoBmp = rememberDiskBitmap(profile.photoPath)
    var nameDraft by remember(profile.name) { mutableStateOf(profile.name) }

    val badges = listOf(
        Triple("Cartucho", Color(0xFF9A78E6), games.isNotEmpty()),
        Triple("Coleção", Color(0xFF4FD1C5), games.size >= 5),
        Triple("Maratona", Color(0xFFFFD23F), mins >= 30),
        Triple("Veterano", Color(0xFFFF7A9E), mins >= 120),
        Triple("Colorido", Color(0xFF63B3ED), games.any { it.sys == "gbc" }),
        Triple("Curador", Color(0xFF4FF08A), games.any { it.fav })
    )
    val unlockedCnt = badges.count { it.third }

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xE607050D))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        val isWide = maxWidth >= 560.dp
        Column(
            modifier = (if (isWide) Modifier.widthIn(max = 600.dp).fillMaxWidth(0.92f).fillMaxHeight(0.92f)
            else Modifier.fillMaxWidth(0.95f).fillMaxHeight(0.90f))
                .clip(RoundedCornerShape(22.dp))
                .background(Brush.verticalGradient(listOf(Color(0xFF211838), Color(0xFF130F21), Color(0xFF0C0A16))))
                .border(2.dp, Brush.linearGradient(listOf(Color(0xFF9A78E6), Color(0xFFFFD23F), Color(0xFF4FF08A))), RoundedCornerShape(22.dp))
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
                .verticalScroll(rememberScrollState())
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            // Premium Collector Trainer Card Header
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(Brush.linearGradient(listOf(Color(0xFF472D80), Color(0xFF2A1D4D), Color(0xFF1D1536))))
                    .border(1.dp, Color(0x88FFD23F), RoundedCornerShape(14.dp))
                    .padding(horizontal = 14.dp, vertical = 11.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                        Box(
                            modifier = Modifier
                                .size(32.dp)
                                .clip(RoundedCornerShape(9.dp))
                                .background(Color(0x33FFFFFF))
                                .border(1.dp, Color(0x55FFFFFF), RoundedCornerShape(9.dp)),
                            contentAlignment = Alignment.Center
                        ) {
                            AmethystGemIcon(Modifier.size(20.dp))
                        }
                        Column {
                            Text("AMETHYST · TRAINER CARD", color = Color.White, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Black, fontSize = 12.sp, letterSpacing = 0.8.sp)
                            Text("ID ${profile.id}", color = Color(0xFFD5C4FF), fontFamily = FontFamily.Monospace, fontSize = 10.sp)
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            "LV.$lv",
                            color = Color(0xFF120D1F),
                            fontWeight = FontWeight.Black,
                            fontSize = 11.sp,
                            modifier = Modifier.background(Brush.horizontalGradient(listOf(Color(0xFFFFE066), Color(0xFFFFB703))), RoundedCornerShape(8.dp)).padding(horizontal = 9.dp, vertical = 4.dp)
                        )
                        Text(
                            rank.uppercase(),
                            color = Color(0xFFFFE680),
                            fontWeight = FontWeight.Bold,
                            fontSize = 10.sp,
                            modifier = Modifier.clip(RoundedCornerShape(8.dp)).background(Color(0x44000000)).border(1.dp, Color(0x66FFD23F), RoundedCornerShape(8.dp)).padding(horizontal = 8.dp, vertical = 4.dp)
                        )
                    }
                }
            }

            // Avatar + Name + XP Bar
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(Color(0x66161126))
                    .border(1.dp, Color(0xFF342954), RoundedCornerShape(14.dp))
                    .padding(12.dp),
                horizontalArrangement = Arrangement.spacedBy(14.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Box(
                    modifier = Modifier
                        .size(92.dp)
                        .clip(RoundedCornerShape(16.dp))
                        .background(Brush.radialGradient(listOf(Color(0xFF2D2150), Color(0xFF0E0B18))))
                        .border(2.dp, Brush.linearGradient(listOf(Color(0xFFFFD23F), Color(0xFF9A78E6))), RoundedCornerShape(16.dp))
                        .clickable { onPickPhoto() },
                    contentAlignment = Alignment.Center
                ) {
                    if (photoBmp != null) {
                        Image(photoBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                    } else {
                        PixelAvatarCanvas(profile.av, Modifier.fillMaxSize(0.76f))
                    }
                    Text(
                        "ALTERAR FOTO",
                        color = Color.White,
                        fontSize = 8.sp,
                        fontWeight = FontWeight.ExtraBold,
                        textAlign = TextAlign.Center,
                        modifier = Modifier.align(Alignment.BottomCenter).fillMaxWidth().background(Color(0xCC090612)).padding(vertical = 3.dp)
                    )
                }

                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    BasicTextField(
                        value = nameDraft,
                        onValueChange = {
                            if (it.length <= 18) {
                                nameDraft = it
                                onUpdateProfile(profile.copy(name = it.trim().ifEmpty { "Player 1" }))
                            }
                        },
                        singleLine = true,
                        textStyle = TextStyle(color = Color.White, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Black, fontSize = 17.sp),
                        cursorBrush = SolidColor(Color(0xFFFFD23F)),
                        modifier = Modifier
                            .fillMaxWidth()
                            .background(Color(0xFF0E0A19), RoundedCornerShape(9.dp))
                            .border(1.dp, Color(0xFF473773), RoundedCornerShape(9.dp))
                            .padding(horizontal = 10.dp, vertical = 7.dp)
                    )
                    // XP Progress bar with percentage
                    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                            Text("EXPERIÊNCIA", color = Color(0xFF9C8FC4), fontSize = 9.sp, fontWeight = FontWeight.Bold)
                            Text("${(xpPct * 100).toInt()}% → LV.${(lv + 1).coerceAtMost(99)}", color = Color(0xFF4FF08A), fontSize = 9.sp, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace)
                        }
                        Box(
                            modifier = Modifier.fillMaxWidth().height(7.dp).clip(RoundedCornerShape(99.dp)).background(Color(0xFF241C3B))
                        ) {
                            Box(
                                modifier = Modifier.fillMaxHeight().fillMaxWidth(xpPct).background(Brush.horizontalGradient(listOf(Color(0xFF9A78E6), Color(0xFF4FF08A), Color(0xFFFFD23F))))
                            )
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                        for (i in 0..3) {
                            val on = profile.photoPath.isEmpty() && profile.av == i
                            Box(
                                modifier = Modifier
                                    .size(30.dp)
                                    .clip(RoundedCornerShape(8.dp))
                                    .background(if (on) Color(0xFF3E2D6B) else Color(0xFF1D1630))
                                    .border(1.5.dp, if (on) Color(0xFFFFD23F) else Color(0xFF342A54), RoundedCornerShape(8.dp))
                                    .clickable { onUpdateProfile(profile.copy(av = i, photoPath = "")) }
                                    .padding(4.dp)
                            ) {
                                PixelAvatarCanvas(i, Modifier.fillMaxSize())
                            }
                        }
                    }
                }
            }

            // 3-Column Stat Strip
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp))
                    .background(Brush.horizontalGradient(listOf(Color(0xFF141024), Color(0xFF1A1430), Color(0xFF141024))))
                    .border(1.dp, Color(0xFF382D5C), RoundedCornerShape(12.dp))
                    .padding(vertical = 11.dp),
                horizontalArrangement = Arrangement.SpaceEvenly
            ) {
                TrainerStat("${games.size}", "JOGOS")
                Box(Modifier.width(1.dp).height(28.dp).background(Color(0xFF2C2348)))
                TrainerStat(formatPlaytime(totMs), "TEMPO")
                Box(Modifier.width(1.dp).height(28.dp).background(Color(0xFF2C2348)))
                TrainerStat("$unlockedCnt / 6", "INSÍGNIAS")
            }

            // Favorite game by playtime
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(Color(0xFF100C1C))
                    .border(1.dp, Color(0xFF2B2344), RoundedCornerShape(10.dp))
                    .padding(10.dp),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                val favBmp = favG?.let { rememberDiskBitmap(it.coverPath) }
                Box(
                    modifier = Modifier
                        .size(48.dp)
                        .clip(RoundedCornerShape(8.dp))
                        .background(Color(0xFF241A3D)),
                    contentAlignment = Alignment.Center
                ) {
                    if (favBmp != null) Image(favBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                    else Text(favG?.sys?.uppercase() ?: "?", color = Color(0xFFA597CC), fontWeight = FontWeight.Bold, fontSize = 11.sp)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text("JOGO FAVORITO (POR TEMPO)", color = Color(0xFFFFD23F), fontSize = 10.sp, fontWeight = FontWeight.Bold)
                    Text(favG?.title ?: "Jogue uma ROM para definir", color = Color.White, fontSize = 14.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    if (favG != null) {
                        Text(
                            "${when (favG.sys) { "gba" -> "Game Boy Advance"; "gbc" -> "Game Boy Color"; else -> "Game Boy" }} · ${formatPlaytime(favG.playedMs)}",
                            color = Color(0xFFA597CC),
                            fontSize = 11.sp
                        )
                    }
                }
            }

            // 6 Custom Medallion Badges
            Row(
                modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                badges.forEach { (nm, col, ok) ->
                    Column(
                        modifier = Modifier
                            .width(82.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (ok) col.copy(alpha = 0.14f) else Color(0xFF100C1C))
                            .border(1.dp, if (ok) col.copy(alpha = 0.7f) else Color(0xFF251E3B), RoundedCornerShape(10.dp))
                            .padding(vertical = 8.dp, horizontal = 4.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        Canvas(modifier = Modifier.size(20.dp).alpha(if (ok) 1f else 0.25f)) {
                            val r = size.minDimension / 2f
                            val cx = size.width / 2f
                            val cy = size.height / 2f
                            val p = Path().apply {
                                moveTo(cx, cy - r)
                                lineTo(cx + r * 0.85f, cy)
                                lineTo(cx, cy + r)
                                lineTo(cx - r * 0.85f, cy)
                                close()
                            }
                            drawPath(p, col)
                        }
                        Text(nm, color = if (ok) Color.White else Color(0xFF6B6188), fontSize = 10.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
                    }
                }
            }

            // Usage table
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .background(Color(0xFF120D1F))
                    .padding(10.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Row(modifier = Modifier.fillMaxWidth()) {
                    Text("JOGO", color = Color(0xFFA597CC), fontSize = 10.sp, fontWeight = FontWeight.Bold, modifier = Modifier.weight(1.8f))
                    Text("SYS", color = Color(0xFFA597CC), fontSize = 10.sp, fontWeight = FontWeight.Bold, modifier = Modifier.weight(0.5f))
                    Text("TEMPO", color = Color(0xFFA597CC), fontSize = 10.sp, fontWeight = FontWeight.Bold, modifier = Modifier.weight(0.8f))
                    Text("USO", color = Color(0xFFA597CC), fontSize = 10.sp, fontWeight = FontWeight.Bold, modifier = Modifier.weight(0.9f))
                }
                if (byTime.isEmpty()) {
                    Text("Nenhum registro de uso ainda.", color = Color(0xFFA597CC), fontSize = 11.sp)
                } else {
                    byTime.take(8).forEach { g ->
                        val pct = if (totMs > 0) (g.playedMs.toFloat() / totMs).coerceIn(0f, 1f) else 0f
                        Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                            Text(g.title, color = Color.White, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1.8f).padding(end = 6.dp))
                            Text(g.sys.uppercase(), color = Color(0xFFCFC4F0), fontSize = 10.sp, modifier = Modifier.weight(0.5f))
                            Text(formatPlaytime(g.playedMs), color = Color(0xFFCFC4F0), fontSize = 10.sp, modifier = Modifier.weight(0.8f))
                            Box(
                                modifier = Modifier
                                    .weight(0.9f)
                                    .height(6.dp)
                                    .clip(RoundedCornerShape(99.dp))
                                    .background(Color(0xFF241A3D))
                            ) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxHeight()
                                        .fillMaxWidth(pct)
                                        .background(Brush.horizontalGradient(listOf(Color(0xFF4FF08A), AccLight)))
                                )
                            }
                        }
                    }
                }
            }

            // Cofre de Saves (Backup Seguro)
            var vaultRefresh by remember { mutableIntStateOf(0) }
            val (savCnt, staCnt, lastBakMs) = remember(vaultRefresh, games.size) { storage.backupStats() }
            val localSnaps = remember(vaultRefresh) { storage.listLocalSnapshots() }
            val lastBakStr = remember(lastBakMs) {
                if (lastBakMs <= 0L) "Nenhum backup externo ainda"
                else java.text.SimpleDateFormat("dd/MM/yyyy HH:mm", Locale.getDefault()).format(java.util.Date(lastBakMs))
            }
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(Color(0xFF100C1C))
                    .border(1.dp, Color(0xFF332854), RoundedCornerShape(10.dp))
                    .padding(12.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text("COFRE DE SAVES (SHA-256)", color = Color(0xFF4FF08A), fontSize = 11.sp, fontWeight = FontWeight.ExtraBold)
                        Text(
                            "$savCnt saves (.sav) · $staCnt states · Último: $lastBakStr",
                            color = Color(0xFFA597CC),
                            fontSize = 10.sp
                        )
                    }
                }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    SetActionBtn("Exportar Tudo (.zip)", Modifier.weight(1f)) { onExportBackup() }
                    SetActionBtn("Restaurar (.zip)", Modifier.weight(1f)) { onImportBackup() }
                }
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    SetActionBtn("Criar Cópia Local", Modifier.weight(1f)) {
                        val f = storage.createLocalSafetySnapshot("cofre")
                        vaultRefresh++
                        onToast(if (f != null) "Cópia segura criada no Cofre!" else "Erro ao criar cópia local")
                    }
                    if (localSnaps.isNotEmpty()) {
                        SetActionBtn("Restaurar Última Cópia", Modifier.weight(1f)) {
                            val ok = storage.restoreLocalSnapshot(localSnaps.first())
                            vaultRefresh++
                            onToast(if (ok) "Última cópia local restaurada!" else "Falha ao restaurar cópia")
                        }
                    }
                }
            }

            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End)) {
                SetActionBtn("📥 Baixar Card PNG", Modifier) { onExportPng(totMs, lv, rank, favG) }
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(10.dp))
                        .background(AccPurple)
                        .clickable { onClose() }
                        .padding(horizontal = 16.dp, vertical = 9.dp)
                ) {
                    Text("Fechar", color = Color.White, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                }
            }
        }
    }
}

@Composable
fun AmethystGemIcon(modifier: Modifier) {
    Canvas(modifier = modifier) {
        val w = size.width; val h = size.height
        val p1 = Path().apply {
            moveTo(w * 0.50f, h * 0.08f); lineTo(w * 0.85f, h * 0.34f)
            lineTo(w * 0.72f, h * 0.90f); lineTo(w * 0.28f, h * 0.90f); lineTo(w * 0.15f, h * 0.34f); close()
        }
        drawPath(p1, Color(0xFF7A55C4))
        val p2 = Path().apply {
            moveTo(w * 0.50f, h * 0.08f); lineTo(w * 0.85f, h * 0.34f)
            lineTo(w * 0.50f, h * 0.52f); lineTo(w * 0.15f, h * 0.34f); close()
        }
        drawPath(p2, Color(0xFFB088FF))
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
                px(0, 0, 16, 16, Color(0xFF2D1F4D))
                px(4, 2, 8, 3, Color(0xFFFF5A76))
                px(3, 5, 10, 2, Color.White)
                px(4, 7, 8, 5, Color(0xFFFFD6A5))
                px(5, 8, 2, 2, Color(0xFF1A1230)); px(9, 8, 2, 2, Color(0xFF1A1230))
                px(4, 12, 8, 4, Color(0xFF38B6FF))
            }
            1 -> {
                px(0, 0, 16, 16, Color(0xFF162238))
                px(3, 3, 10, 8, Color(0xFF8F9BB3))
                px(4, 5, 8, 3, Color(0xFF120D1F))
                px(5, 6, 2, 1, Color(0xFF4FF08A)); px(9, 6, 2, 1, Color(0xFF4FF08A))
                px(7, 1, 2, 2, Color(0xFFFFD23F))
                px(4, 11, 8, 4, Color(0xFF5E6B85))
            }
            2 -> {
                px(0, 0, 16, 16, Color(0xFF1F1433))
                px(3, 4, 10, 10, Color(0xFFE2D9FF))
                px(5, 6, 2, 2, Color(0xFF1A1230)); px(9, 6, 2, 2, Color(0xFF1A1230))
                px(6, 10, 4, 1, Color(0xFFFF5A76))
            }
            else -> {
                px(0, 0, 16, 16, Color(0xFF1B1236))
                px(4, 2, 8, 12, Color(0xFF9A78E6))
                px(5, 3, 6, 4, Color(0xFF9BBC0F))
                px(5, 9, 2, 2, Color(0xFF1A1230))
                px(10, 9, 2, 2, Color(0xFFFF5A76))
            }
        }
    }
}

@Composable
private fun TopPillBtn(text: String, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(11.dp))
            .background(Color(0x24FFFFFF))
            .clickable { onClick() }
            .padding(horizontal = 11.dp, vertical = 7.dp)
    ) {
        Text(text, color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold)
    }
}

@Composable
private fun ChipBtn(label: String, count: Int?, selected: Boolean, accent: Color, onClick: () -> Unit) {
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(10.dp))
            .background(if (selected) accent else Color(0xB8140F23))
            .border(1.dp, if (selected) Color.Transparent else Color(0x22FFFFFF), RoundedCornerShape(10.dp))
            .clickable { onClick() }
            .padding(horizontal = 11.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = if (selected) Color(0xFF120D1F) else Color(0xFFCFC4F0), fontSize = 11.sp, fontWeight = FontWeight.Bold)
        if (count != null) {
            Text(
                "$count",
                color = if (selected) Color(0xFF120D1F) else Color.White,
                fontSize = 10.sp,
                fontWeight = FontWeight.ExtraBold,
                modifier = Modifier
                    .background(if (selected) Color(0x28000000) else Color(0x20FFFFFF), RoundedCornerShape(999.dp))
                    .padding(horizontal = 6.dp, vertical = 1.dp)
            )
        }
    }
}

@Composable
private fun MetaStat(k: String, v: String) {
    Column {
        Text(k, color = Color(0x99FFFFFF), fontSize = 9.sp, fontWeight = FontWeight.Bold)
        Text(v, color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold)
    }
}

@Composable
private fun ActionChipBtn(text: String, gold: Boolean, danger: Boolean = false, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(if (danger) Color(0xFFC2335F) else if (gold) Color(0x38FFD23F) else Color(0x24FFFFFF))
            .clickable { onClick() }
            .padding(horizontal = 13.dp, vertical = 8.dp)
    ) {
        Text(text, color = if (gold) Color(0xFFFFD23F) else Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold)
    }
}

@Composable
private fun TrainerStat(value: String, label: String) {
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Text(value, color = Color.White, fontSize = 15.sp, fontWeight = FontWeight.ExtraBold, fontFamily = FontFamily.Monospace)
        Text(label, color = Color(0xFF9E92C4), fontSize = 9.sp, fontWeight = FontWeight.Bold, letterSpacing = 0.6.sp)
    }
}

@Composable
private fun SetSectionHeader(title: String) {
    Text(
        title,
        color = Color(0xFF9A78E6),
        fontSize = 11.sp,
        fontWeight = FontWeight.Bold,
        letterSpacing = 0.8.sp,
        modifier = Modifier.padding(start = 4.dp, top = 2.dp)
    )
}

@Composable
private fun SetSectionCard(content: @Composable () -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(Color(0xFF191821))
            .border(1.dp, Color(0xFF262432), RoundedCornerShape(12.dp))
    ) {
        content()
    }
}

@Composable
private fun SetDivider() {
    HorizontalDivider(color = Color(0xFF252330), thickness = 1.dp, modifier = Modifier.padding(horizontal = 14.dp))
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
                color = if (danger) Color(0xFFFF6B84) else Color.White,
                fontSize = 13.sp,
                fontWeight = FontWeight.Medium
            )
            if (subtitle != null) {
                Text(subtitle, color = Color(0xFF8E8A9E), fontSize = 11.sp)
            }
        }
        Text("›", color = Color(0xFF7D7990), fontSize = 18.sp, fontWeight = FontWeight.Light)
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
            Text(title, color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Medium)
            Text(subtitle, color = Color(0xFF8E8A9E), fontSize = 11.sp)
        }
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = Color(0xFF7A55C4),
                uncheckedThumbColor = Color(0xFF9C98AE),
                uncheckedTrackColor = Color(0xFF2B2838)
            )
        )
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
        Text(label, color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Medium)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(8.dp))
                .background(Color(0xFF111018))
                .padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp)
        ) {
            options.forEachIndexed { idx, opt ->
                val isSel = selected == idx
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(6.dp))
                        .background(if (isSel) Color(0xFF6B47B5) else Color.Transparent)
                        .clickable { onSelect(idx) }
                        .padding(vertical = 6.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        opt,
                        color = if (isSel) Color.White else Color(0xFF9C98AE),
                        fontSize = 11.sp,
                        fontWeight = if (isSel) FontWeight.SemiBold else FontWeight.Normal,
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
            Text(label, color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Medium)
            Text(valueText, color = Color(0xFFBFA8FF), fontSize = 12.sp, fontWeight = FontWeight.SemiBold, fontFamily = FontFamily.Monospace)
        }
        Slider(
            value = value,
            onValueChange = onChange,
            valueRange = range,
            modifier = Modifier.fillMaxWidth(),
            colors = SliderDefaults.colors(
                thumbColor = Color(0xFFBFA8FF),
                activeTrackColor = Color(0xFF7A55C4),
                inactiveTrackColor = Color(0xFF2B2838)
            )
        )
    }
}

@Composable
private fun SetActionBtn(text: String, modifier: Modifier, onClick: () -> Unit) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(8.dp))
            .background(Color(0xFF282536))
            .clickable { onClick() }
            .padding(horizontal = 12.dp, vertical = 10.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(text, color = Color.White, fontWeight = FontWeight.Medium, fontSize = 12.sp, maxLines = 1)
    }
}
