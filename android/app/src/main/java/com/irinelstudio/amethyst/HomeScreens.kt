package com.irinelstudio.amethyst

import android.graphics.Bitmap
import android.graphics.BitmapFactory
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
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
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
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.io.File

private val BgDark = Color(0xFF07050D)
private val AccPurple = Color(0xFF7A55C4)
private val AccLight = Color(0xFFA283EE)
private val GbColor = Color(0xFF9BBC0F)
private val GbcColor = Color(0xFFA283EE)

@Composable
fun rememberDiskBitmap(path: String): ImageBitmap? {
    return remember(path) {
        if (path.isEmpty() || !File(path).exists()) null
        else try {
            BitmapFactory.decodeFile(path)?.asImageBitmap()
        } catch (_: Exception) {
            null
        }
    }
}

@Composable
fun AmethystHomeScreen(
    games: List<GameMeta>,
    profile: ProfileData,
    settings: AppSettings,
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
    var sortMode by remember { mutableIntStateOf(0) } // 0=Recentes, 1=A-Z, 2=Mais jogados, 3=Nota
    var confirmDeleteId by remember { mutableStateOf<String?>(null) }

    val filtered = remember(games, sysFilter, favOnly, search, sortMode) {
        var l = if (sysFilter == "*") games else games.filter { it.sys == sysFilter }
        if (favOnly) l = l.filter { it.fav }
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
        // Ambient cover backdrop
        if (bgBitmap != null) {
            Image(
                bitmap = bgBitmap,
                contentDescription = null,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize().alpha(0.32f)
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
                        TopPillBtn(if (gridView) "☰ Carrossel" else "⊞ Grade", onClick = onToggleGrid)
                    }
                    TopPillBtn("⚙ Config", onClick = onOpenSettings)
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
                    Column(
                        modifier = Modifier.fillMaxSize(),
                        verticalArrangement = Arrangement.spacedBy(8.dp)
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
                            ChipBtn("‹ Consoles", null, false, Color.White, onOpenHub)
                            ChipBtn("Todos", games.size, sysFilter == "*", Color.White) { onSelectConsole("*") }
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
                            val sysCol = if (activeGame.sys == "gbc") GbcColor else GbColor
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
                                            if (activeGame.sys == "gbc") "GAME BOY COLOR" else "GAME BOY",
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

                                    Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                                        if (activeGame.year.isNotEmpty()) MetaStat("ANO", activeGame.year)
                                        MetaStat("TEMPO", formatPlaytime(activeGame.playedMs))
                                        MetaStat("TAMANHO", "${activeGame.size / 1024} KB")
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
                                            Text("▶ Jogar", fontWeight = FontWeight.ExtraBold, fontSize = 13.sp)
                                        }
                                        ActionChipBtn(if (activeGame.fav) "★ Favorito" else "☆ Favoritar", activeGame.fav) {
                                            onToggleFav(activeGame)
                                        }
                                        ActionChipBtn("↻ Capa", false) { onRefreshMeta(activeGame) }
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
                                        .size(96.dp)
                                        .clip(RoundedCornerShape(14.dp))
                                        .background(Color(0x14FFFFFF))
                                        .border(2.dp, sysCol, RoundedCornerShape(14.dp)),
                                    contentAlignment = Alignment.Center
                                ) {
                                    if (heroBmp != null) {
                                        Image(heroBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                                    } else {
                                        Text(activeGame.sys.uppercase(), color = Color(0x77FFFFFF), fontWeight = FontWeight.Bold)
                                    }
                                }
                            }

                            // Games Carousel / Grid
                            if (gridView) {
                                LazyVerticalGrid(
                                    columns = GridCells.Adaptive(112.dp),
                                    modifier = Modifier.weight(1f).fillMaxWidth(),
                                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                                    verticalArrangement = Arrangement.spacedBy(10.dp)
                                ) {
                                    items(filtered, key = { it.id }) { g ->
                                        GameCard(g, g.id == activeGame.id, Modifier.fillMaxWidth().aspectRatio(10f / 9f)) {
                                            if (g.id == activeGame.id) onLaunchGame(g) else onSelectGame(g)
                                        }
                                    }
                                }
                            } else {
                                LazyRow(
                                    modifier = Modifier.weight(1f).fillMaxWidth(),
                                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    items(filtered, key = { it.id }) { g ->
                                        GameCard(g, g.id == activeGame.id, Modifier.fillMaxHeight(0.88f).aspectRatio(10f / 9f)) {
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

@Composable
private fun ConsoleHubView(
    games: List<GameMeta>,
    quickResume: Boolean,
    onSelectConsole: (String) -> Unit,
    onQuickResume: (GameMeta) -> Unit
) {
    val gbcGames = remember(games) { games.filter { it.sys == "gbc" } }
    val gbGames = remember(games) { games.filter { it.sys == "gb" } }
    val gbcCount = gbcGames.size
    val gbCount = gbGames.size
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

    Column(
        modifier = Modifier.fillMaxSize(),
        verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        if (quickResume && lastGame != null) {
            Row(
                modifier = Modifier
                    .widthIn(max = 640.dp)
                    .fillMaxWidth(0.95f)
                    .clip(RoundedCornerShape(14.dp))
                    .background(Color(0xD8251A44))
                    .border(1.dp, Color(0xFF6B47B5), RoundedCornerShape(14.dp))
                    .clickable { onQuickResume(lastGame) }
                    .padding(horizontal = 14.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("CONTINUAR ÚLTIMO JOGO", color = Color(0xFFFFD23F), fontSize = 10.sp, fontWeight = FontWeight.ExtraBold)
                    Text(lastGame.title, color = Color.White, fontSize = 14.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
                Text(
                    "▶ Retomar",
                    color = Color(0xFF120D1F),
                    fontSize = 11.sp,
                    fontWeight = FontWeight.ExtraBold,
                    modifier = Modifier.background(Color(0xFF4FF08A), RoundedCornerShape(999.dp)).padding(horizontal = 12.dp, vertical = 5.dp)
                )
            }
        }

        Row(
            modifier = Modifier.horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(18.dp, Alignment.CenterHorizontally),
            verticalAlignment = Alignment.CenterVertically
        ) {
            ConsoleCard("gbc", "GBC", "Game Boy Color", gbcCount, gbcMs, GbcColor, dy) { onSelectConsole("gbc") }
            ConsoleCard("gb", "GB", "Game Boy", gbCount, gbMs, GbColor, -dy) { onSelectConsole("gb") }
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
    onClick: () -> Unit
) {
    Row(
        modifier = Modifier
            .widthIn(min = 240.dp, max = 320.dp)
            .clip(RoundedCornerShape(20.dp))
            .background(Brush.linearGradient(listOf(Color(0xEB2D224C), Color(0xF5130E22))))
            .border(1.5.dp, accent.copy(alpha = 0.7f), RoundedCornerShape(20.dp))
            .clickable { onClick() }
            .padding(18.dp),
        horizontalArrangement = Arrangement.spacedBy(14.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        ConsoleIllustration(sys, Modifier.size(70.dp, 102.dp).graphicsLayer { translationY = floatY })
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(tag, color = accent, fontSize = 11.sp, fontWeight = FontWeight.ExtraBold)
            Text(name, color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold)
            val sub = if (count > 0) "$count ${if (count == 1) "jogo" else "jogos"} • ${formatPlaytime(playedMs)}" else "Adicionar ROM"
            Text(
                sub,
                color = Color(0xFFCFC4F0),
                fontSize = 12.sp
            )
            Spacer(Modifier.height(4.dp))
            Text(
                "Abrir →",
                color = Color(0xFF120D1F),
                fontSize = 11.sp,
                fontWeight = FontWeight.ExtraBold,
                modifier = Modifier
                    .background(accent, RoundedCornerShape(999.dp))
                    .padding(horizontal = 12.dp, vertical = 4.dp)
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
            .background(Color(0xFF241B3D))
            .clickable { onClick() }
    ) {
        if (bmp != null) {
            Image(bmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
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
    sessionDurationText: String,
    fpsText: Int,
    cartInfo: IntArray,
    settings: AppSettings,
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
    onResetGame: () -> Unit,
    onExitToHome: () -> Unit,
    onEditLayout: () -> Unit,
    onPickFolder: () -> Unit,
    onPickFiles: () -> Unit,
    onClearStates: () -> Unit,
    onResetDefaults: () -> Unit,
    mappingKeyTarget: String?,
    onStartMappingKey: (String?) -> Unit
) {
    val tabs = if (inGame) listOf("Jogo", "Controles", "Vídeo", "Áudio", "Sistema")
    else listOf("Controles", "Vídeo", "Áudio", "Sistema")
    var tab by remember(inGame) { mutableStateOf(tabs.first()) }
    var confirmResetPending by remember { mutableStateOf(false) }
    var cheatInput by remember { mutableStateOf("") }
    var notesDraft by remember(activeGame?.id) { mutableStateOf(activeGame?.notes ?: "") }
    var slotRefresh by remember { mutableIntStateOf(0) }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xDC080510))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        Column(
            modifier = Modifier
                .widthIn(max = 580.dp)
                .fillMaxWidth(0.92f)
                .heightIn(max = 500.dp)
                .clip(RoundedCornerShape(20.dp))
                .background(Color(0xF51E1634))
                .border(2.dp, Color(0xFF4B3A78), RoundedCornerShape(20.dp))
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                tabs.forEach { t ->
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (tab == t) AccPurple else Color(0xFF34285A))
                            .clickable { tab = t }
                            .padding(vertical = 8.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(t, color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold, maxLines = 1)
                    }
                }
            }

            Column(
                modifier = Modifier
                    .weight(1f, fill = false)
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                when (tab) {
                    "Jogo" -> {
                        SetPrimaryBtn("▶ Continuar ($sessionDurationText)", onClose)
                        // 4 Save State Slots with Thumbnails
                        Text("Slots de Save State", color = Color(0xFFCFC4F0), fontSize = 11.sp, fontWeight = FontWeight.Bold)
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth()) {
                            for (slot in 0..3) {
                                val thumbPath = activeGame?.let { storage.stateThumbFile(it.sramKey, slot).takeIf { f -> f.exists() }?.absolutePath } ?: ""
                                val thumbBmp = rememberDiskBitmap(thumbPath)
                                val hasSt = remember(activeGame?.sramKey, slotRefresh) { activeGame?.let { storage.hasState(it.sramKey, slot) } ?: false }
                                Column(
                                    modifier = Modifier
                                        .weight(1f)
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(if (activeSlot == slot) Color(0xFF3F2C70) else Color(0xFF281E44))
                                        .border(1.5.dp, if (activeSlot == slot) Color(0xFFFFD23F) else Color(0x33FFFFFF), RoundedCornerShape(10.dp))
                                        .clickable { onSelectSlot(slot) }
                                        .padding(6.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally,
                                    verticalArrangement = Arrangement.spacedBy(4.dp)
                                ) {
                                    Box(
                                        modifier = Modifier.fillMaxWidth().height(44.dp).clip(RoundedCornerShape(6.dp)).background(Color(0xFF140E24)),
                                        contentAlignment = Alignment.Center
                                    ) {
                                        if (thumbBmp != null) {
                                            Image(thumbBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                                        } else {
                                            Text(if (hasSt) "Salvo" else "Vazio", color = Color(0xFF9E92C4), fontSize = 10.sp)
                                        }
                                    }
                                    Text("Slot ${slot + 1}", color = Color.White, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                                }
                            }
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SetActionBtn("Salvar Slot ${activeSlot + 1}", Modifier.weight(1f)) {
                                onSaveState(activeSlot)
                                slotRefresh++
                            }
                            SetActionBtn("Carregar Slot ${activeSlot + 1}", Modifier.weight(1f)) {
                                onLoadState(activeSlot)
                            }
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            if (settings.rewindOn) {
                                SetActionBtn("⏪ Rewind", Modifier.weight(1f), onRewindStep)
                            }
                            SetActionBtn("📸 Capturar Tela", Modifier.weight(1f), onScreenshot)
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SetActionBtn("Turbo: ${if (fastForward) "ON" else "OFF"}", Modifier.weight(1f), onToggleFastForward)
                            if (settings.slowMo) {
                                SetActionBtn("Slow 0.5x: ${if (slowMotion) "ON" else "OFF"}", Modifier.weight(1f), onToggleSlowMotion)
                            }
                            SetActionBtn("Paleta DMG", Modifier.weight(1f)) {
                                onUpdateSettings(settings.copy(pal = (settings.pal + 1) % 5))
                            }
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SetActionBtn("Exportar .sav", Modifier.weight(1f), onExportSav)
                            SetActionBtn("Importar .sav", Modifier.weight(1f), onImportSav)
                        }
                        // Cheats Section
                        if (activeGame != null) {
                            Text("Cheats (GameShark / GameGenie)", color = Color(0xFFCFC4F0), fontSize = 11.sp, fontWeight = FontWeight.Bold)
                            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                                BasicTextField(
                                    value = cheatInput,
                                    onValueChange = { cheatInput = it.uppercase() },
                                    singleLine = true,
                                    textStyle = TextStyle(color = Color.White, fontSize = 12.sp, fontFamily = FontFamily.Monospace),
                                    cursorBrush = SolidColor(Color(0xFFFFD23F)),
                                    modifier = Modifier
                                        .weight(1f)
                                        .background(Color(0xFF120D1F), RoundedCornerShape(8.dp))
                                        .border(1.dp, Color(0x44FFFFFF), RoundedCornerShape(8.dp))
                                        .padding(horizontal = 10.dp, vertical = 8.dp),
                                    decorationBox = { inner ->
                                        if (cheatInput.isEmpty()) Text("Ex: 010FF6C5 ou XXX-YYY-ZZZ", color = Color(0xFF7D709C), fontSize = 11.sp)
                                        inner()
                                    }
                                )
                                Text(
                                    "+ Add",
                                    color = Color(0xFF120D1F),
                                    fontSize = 11.sp,
                                    fontWeight = FontWeight.ExtraBold,
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(8.dp))
                                        .background(Color(0xFF4FF08A))
                                        .clickable {
                                            val code = cheatInput.trim()
                                            if (code.isNotEmpty()) {
                                                onUpdateGameMeta(activeGame.copy(cheats = activeGame.cheats + code))
                                                cheatInput = ""
                                            }
                                        }
                                        .padding(horizontal = 12.dp, vertical = 8.dp)
                                )
                            }
                            activeGame.cheats.forEachIndexed { idx, code ->
                                Row(
                                    modifier = Modifier.fillMaxWidth().background(Color(0xFF281E44), RoundedCornerShape(8.dp)).padding(horizontal = 10.dp, vertical = 6.dp),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                    verticalAlignment = Alignment.CenterVertically
                                ) {
                                    Text(code, color = Color(0xFFFFD23F), fontFamily = FontFamily.Monospace, fontSize = 11.sp)
                                    Text("✕", color = Color(0xFFFF5A76), fontWeight = FontWeight.Bold, modifier = Modifier.clickable {
                                        onUpdateGameMeta(activeGame.copy(cheats = activeGame.cheats.filterIndexed { i, _ -> i != idx }))
                                    })
                                }
                            }
                            // Game Notes
                            Text("Notas do Jogo", color = Color(0xFFCFC4F0), fontSize = 11.sp, fontWeight = FontWeight.Bold)
                            BasicTextField(
                                value = notesDraft,
                                onValueChange = {
                                    notesDraft = it
                                    onUpdateGameMeta(activeGame.copy(notes = it))
                                },
                                textStyle = TextStyle(color = Color.White, fontSize = 12.sp),
                                cursorBrush = SolidColor(Color(0xFFFFD23F)),
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .background(Color(0xFF120D1F), RoundedCornerShape(8.dp))
                                    .border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(8.dp))
                                    .padding(10.dp),
                                decorationBox = { inner ->
                                    if (notesDraft.isEmpty()) Text("Anote senhas, objetivos ou progresso...", color = Color(0xFF7D709C), fontSize = 11.sp)
                                    inner()
                                }
                            )
                        }
                        // Technical Cart Info
                        val mbcName = when (cartInfo.getOrNull(0) ?: 0) {
                            1 -> "MBC1"
                            3 -> if ((cartInfo.getOrNull(1) ?: 0) == 1) "MBC3 + RTC" else "MBC3"
                            5 -> "MBC5"
                            else -> "ROM Pura"
                        }
                        val modeName = if ((cartInfo.getOrNull(2) ?: 0) == 1) "CGB" else "DMG"
                        val romKb = (cartInfo.getOrNull(3) ?: 0) / 1024
                        val sramKb = (cartInfo.getOrNull(4) ?: 0) / 1024
                        Text(
                            "Cartucho: $mbcName • $modeName • ${romKb}KB ROM • ${sramKb}KB SRAM • $fpsText FPS",
                            color = Color(0xFFA799CC),
                            fontSize = 10.sp,
                            fontFamily = FontFamily.Monospace
                        )
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SetActionBtn(
                                if (confirmResetPending) "Confirmar Reinício?" else "Reiniciar",
                                Modifier.weight(1f)
                            ) {
                                if (settings.confirmReset && !confirmResetPending) {
                                    confirmResetPending = true
                                } else {
                                    confirmResetPending = false
                                    onResetGame()
                                }
                            }
                            SetActionBtn("Trocar de jogo", Modifier.weight(1f), onExitToHome)
                        }
                    }
                    "Controles" -> {
                        SetPrimaryBtn("Editar layout da tela (Retrato / Paisagem)", onEditLayout)
                        SetSliderRow("Opacidade", settings.op, 0.2f..1f) { onUpdateSettings(settings.copy(op = it)) }
                        SetSliderRow("Tamanho", settings.sc, 0.7f..1.5f) { onUpdateSettings(settings.copy(sc = it)) }
                        SetSliderRow("Zona morta D-pad", settings.dz.toFloat(), 8f..22f) { onUpdateSettings(settings.copy(dz = it.toInt())) }
                        SetSegRow("Vibração tátil", listOf("Não", "Sim"), if (settings.hap) 1 else 0) {
                            onUpdateSettings(settings.copy(hap = it == 1))
                        }
                        SetSegRow("Mostrar controles", listOf("Não", "Sim"), if (settings.pad) 1 else 0) {
                            onUpdateSettings(settings.copy(pad = it == 1))
                        }
                        SetSegRow("Ocultar com Gamepad", listOf("Não", "Sim"), if (settings.hideOnPad) 1 else 0) {
                            onUpdateSettings(settings.copy(hideOnPad = it == 1))
                        }
                        SetSegRow("Botão Turbo", listOf("Alternar", "Segurar"), if (settings.ffHold) 1 else 0) {
                            onUpdateSettings(settings.copy(ffHold = it == 1))
                        }
                        SetSegRow("Botão Rewind na tela", listOf("Não", "Sim"), if (settings.rwBtn) 1 else 0) {
                            onUpdateSettings(settings.copy(rwBtn = it == 1))
                        }
                        SetSegRow("Quick Save/Load na tela", listOf("Não", "Sim"), if (settings.qslBtn) 1 else 0) {
                            onUpdateSettings(settings.copy(qslBtn = it == 1))
                        }
                        Text("Mapeamento Gamepad / Teclado", color = Color(0xFFCFC4F0), fontSize = 11.sp, fontWeight = FontWeight.Bold)
                        val mapItems = listOf("a" to "Botão A", "b" to "Botão B", "sel" to "Select", "start" to "Start", "ff" to "Turbo")
                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp), modifier = Modifier.horizontalScroll(rememberScrollState())) {
                            mapItems.forEach { (k, label) ->
                                val active = mappingKeyTarget == k
                                val code = settings.keymap[k]
                                val txt = if (active) "$label: [Aperte]" else if (code != null) "$label (#$code)" else label
                                Text(
                                    txt,
                                    color = Color.White,
                                    fontSize = 11.sp,
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(8.dp))
                                        .background(if (active) Color(0xFF7A55C4) else Color(0xFF34285A))
                                        .clickable { onStartMappingKey(if (active) null else k) }
                                        .padding(horizontal = 10.dp, vertical = 6.dp)
                                )
                            }
                        }
                    }
                    "Vídeo" -> {
                        SetSegRow("Tela", listOf("Original", "Preencher"), settings.fit) { onUpdateSettings(settings.copy(fit = it)) }
                        SetSegRow("Moldura (Bezel)", listOf("Não", "Sim"), if (settings.bezel) 1 else 0) { onUpdateSettings(settings.copy(bezel = it == 1)) }
                        SetSegRow("Filtro", listOf("Pixelado", "Suave"), settings.lin) { onUpdateSettings(settings.copy(lin = it)) }
                        SetSegRow("Efeito", listOf("Nenhum", "Scan", "Grade", "Ambos"), settings.fx) { onUpdateSettings(settings.copy(fx = it)) }
                        SetSegRow("LCD Ghosting", listOf("Off", "Suave", "Forte"), if (settings.ghost <= 0.05f) 0 else if (settings.ghost < 0.45f) 1 else 2) {
                            val g = when (it) { 1 -> 0.32f; 2 -> 0.55f; else -> 0f }
                            onUpdateSettings(settings.copy(ghost = g))
                        }
                        SetSliderRow("Brilho", settings.bright, 0.7f..1.3f) { onUpdateSettings(settings.copy(bright = it)) }
                        SetSliderRow("Contraste", settings.contrast, 0.7f..1.4f) { onUpdateSettings(settings.copy(contrast = it)) }
                        SetSliderRow("Saturação", settings.sat, 0.5f..1.4f) { onUpdateSettings(settings.copy(sat = it)) }
                        SetSegRow("Paleta GB", listOf("Verde", "Cinza", "Âmbar", "Contraste", "Custom"), settings.pal) { onUpdateSettings(settings.copy(pal = it)) }
                        if (settings.pal == 4) {
                            val presets = listOf(0xFF9BBC0FL, 0xFF8BAC0FL, 0xFF306230L, 0xFF0F380FL, 0xFFE6D6FFL, 0xFF9A78E6L, 0xFF4B327EL, 0xFF18102CL, 0xFFFFFFFFL, 0xFFFFB86CL, 0xFF8F3D00L, 0xFF220B00L)
                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                                Text("Cores DMG:", color = Color(0xFFCFC4F0), fontSize = 11.sp)
                                for (idx in 0..3) {
                                    val c = settings.customPal.getOrElse(idx) { 0xFFFFFFFFL }
                                    Box(
                                        modifier = Modifier
                                            .size(26.dp)
                                            .clip(RoundedCornerShape(6.dp))
                                            .background(Color(c))
                                            .border(1.5.dp, Color.White, RoundedCornerShape(6.dp))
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
                        SetSegRow("Pular quadros", listOf("Não", "Auto", "1", "2"), settings.fs) { onUpdateSettings(settings.copy(fs = it)) }
                        SetSegRow("Turbo", listOf("2x", "3x", "4x"), settings.spd) { onUpdateSettings(settings.copy(spd = it)) }
                        SetSegRow("Slow Motion 0.5x", listOf("Não", "Sim"), if (settings.slowMo) 1 else 0) { onUpdateSettings(settings.copy(slowMo = it == 1)) }
                        SetSegRow("Economia Bateria (30fps)", listOf("Não", "Sim"), if (settings.batSaver) 1 else 0) { onUpdateSettings(settings.copy(batSaver = it == 1)) }
                    }
                    "Áudio" -> {
                        SetActionBtn("Som: ${if (settings.mute) "desligado" else "ligado"}", Modifier.fillMaxWidth()) {
                            onUpdateSettings(settings.copy(mute = !settings.mute))
                        }
                        SetSliderRow("Volume (até 150%)", settings.vol, 0f..1.5f) { onUpdateSettings(settings.copy(vol = it)) }
                        SetSegRow("Qualidade", listOf("Econômica", "Padrão"), settings.aq) { onUpdateSettings(settings.copy(aq = it)) }
                        SetSegRow("Buffer", listOf("Baixo", "Normal", "Seguro"), settings.lat) { onUpdateSettings(settings.copy(lat = it)) }
                        SetSegRow("Pausar em Chamadas", listOf("Não", "Sim"), if (settings.audioFocus) 1 else 0) { onUpdateSettings(settings.copy(audioFocus = it == 1)) }
                    }
                    "Sistema" -> {
                        SetPrimaryBtn("📁 Adicionar pasta de ROMs", onPickFolder)
                        SetActionBtn("+ Adicionar ROM (.gb / .gbc / .zip)", Modifier.fillMaxWidth(), onPickFiles)
                        SetSegRow("Modelo GB", listOf("Auto", "DMG", "CGB"), settings.sysm) { onUpdateSettings(settings.copy(sysm = it)) }
                        SetSegRow("Auto-save SRAM", listOf("Não", "15s", "Pausa"), settings.asv) { onUpdateSettings(settings.copy(asv = it)) }
                        SetSegRow("Auto-Save/Load State", listOf("Não", "Sim"), if (settings.autoState) 1 else 0) { onUpdateSettings(settings.copy(autoState = it == 1)) }
                        SetSegRow("Rewind (Voltar Tempo)", listOf("Não", "Sim"), if (settings.rewindOn) 1 else 0) { onUpdateSettings(settings.copy(rewindOn = it == 1)) }
                        SetSegRow("Mostrar FPS", listOf("Não", "Sim"), if (settings.sfps) 1 else 0) { onUpdateSettings(settings.copy(sfps = it == 1)) }
                        SetSegRow("Relógio & Bateria", listOf("Não", "Sim"), if (settings.showClockBat) 1 else 0) { onUpdateSettings(settings.copy(showClockBat = it == 1)) }
                        SetSegRow("Selo de Velocidade", listOf("Não", "Sim"), if (settings.showFfBadge) 1 else 0) { onUpdateSettings(settings.copy(showFfBadge = it == 1)) }
                        SetSegRow("Confirmar Reinício", listOf("Não", "Sim"), if (settings.confirmReset) 1 else 0) { onUpdateSettings(settings.copy(confirmReset = it == 1)) }
                        SetSegRow("Continuar no Hub", listOf("Não", "Sim"), if (settings.quickResumeHub) 1 else 0) { onUpdateSettings(settings.copy(quickResumeHub = it == 1)) }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SetActionBtn("Exportar Backup", Modifier.weight(1f), onExportBackup)
                            SetActionBtn("Importar Backup", Modifier.weight(1f), onImportBackup)
                        }
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            SetActionBtn("Limpar save states", Modifier.weight(1f), onClearStates)
                            SetActionBtn("Restaurar padrões", Modifier.weight(1f), onResetDefaults)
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
    onUpdateProfile: (ProfileData) -> Unit,
    onPickPhoto: () -> Unit,
    onExportPng: (Long, Int, String, GameMeta?) -> Unit,
    onClose: () -> Unit
) {
    val totMs = remember(games) { games.sumOf { it.playedMs } }
    val mins = totMs / 60000L
    val lv = (1 + (mins / 10).toInt() + games.size).coerceAtMost(99)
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

    Box(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xDC080510))
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClose
            ),
        contentAlignment = Alignment.Center
    ) {
        Column(
            modifier = Modifier
                .widthIn(max = 560.dp)
                .fillMaxWidth(0.92f)
                .heightIn(max = 520.dp)
                .clip(RoundedCornerShape(14.dp))
                .background(Color(0xFF19122B))
                .border(3.dp, AccPurple, RoundedCornerShape(14.dp))
                .clickable(
                    interactionSource = remember { MutableInteractionSource() },
                    indication = null,
                    onClick = {}
                )
                .verticalScroll(rememberScrollState())
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            // Trainer card header
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .background(Brush.horizontalGradient(listOf(Color(0xFF3D2A73), Color(0xFF251A44))))
                    .border(1.5.dp, Color(0xFF5D4894), RoundedCornerShape(8.dp))
                    .padding(horizontal = 12.dp, vertical = 8.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("AMETHYST • TRAINER CARD", color = Color.White, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, fontSize = 11.sp)
                Text(profile.id, color = Color(0xFFCFC4F0), fontFamily = FontFamily.Monospace, fontSize = 11.sp)
                Text(
                    "LV.$lv · $rank",
                    color = Color(0xFF120D1F),
                    fontWeight = FontWeight.Black,
                    fontSize = 10.sp,
                    modifier = Modifier.background(Color(0xFFFFD23F), RoundedCornerShape(6.dp)).padding(horizontal = 8.dp, vertical = 2.dp)
                )
            }

            // Avatar + Name
            Row(horizontalArrangement = Arrangement.spacedBy(14.dp), verticalAlignment = Alignment.CenterVertically) {
                Box(
                    modifier = Modifier
                        .size(86.dp)
                        .clip(RoundedCornerShape(10.dp))
                        .background(Color(0xFF120D1F))
                        .border(2.5.dp, AccLight, RoundedCornerShape(10.dp))
                        .clickable { onPickPhoto() },
                    contentAlignment = Alignment.Center
                ) {
                    if (photoBmp != null) {
                        Image(photoBmp, null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
                    } else {
                        PixelAvatarCanvas(profile.av, Modifier.fillMaxSize(0.8f))
                    }
                    Text(
                        "Trocar",
                        color = Color.White,
                        fontSize = 9.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.align(Alignment.BottomCenter).fillMaxWidth().background(Color(0xC00C0818)).padding(vertical = 2.dp)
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
                        textStyle = TextStyle(color = Color.White, fontFamily = FontFamily.Monospace, fontWeight = FontWeight.Bold, fontSize = 17.sp),
                        cursorBrush = SolidColor(Color(0xFFFFD23F)),
                        modifier = Modifier
                            .fillMaxWidth()
                            .background(Color(0xFF110B1F), RoundedCornerShape(8.dp))
                            .border(1.5.dp, Color(0xFF3B2D63), RoundedCornerShape(8.dp))
                            .padding(horizontal = 10.dp, vertical = 6.dp)
                    )
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        for (i in 0..3) {
                            val on = profile.photoPath.isEmpty() && profile.av == i
                            Box(
                                modifier = Modifier
                                    .size(30.dp)
                                    .clip(RoundedCornerShape(7.dp))
                                    .background(if (on) Color(0xFF3B2A63) else Color(0xFF241A3D))
                                    .border(1.5.dp, if (on) Color(0xFFFFD23F) else Color(0xFF3B2D63), RoundedCornerShape(7.dp))
                                    .clickable { onUpdateProfile(profile.copy(av = i, photoPath = "")) }
                                    .padding(4.dp)
                            ) {
                                PixelAvatarCanvas(i, Modifier.fillMaxSize())
                            }
                        }
                        Box(
                            modifier = Modifier
                                .size(30.dp)
                                .clip(RoundedCornerShape(7.dp))
                                .background(Color(0xFF241A3D))
                                .border(1.5.dp, Color(0xFF3B2D63), RoundedCornerShape(7.dp))
                                .clickable { onPickPhoto() },
                            contentAlignment = Alignment.Center
                        ) {
                            Text("📷", fontSize = 13.sp)
                        }
                    }
                }
            }

            // Favorite game by playtime
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(Color(0xFF120D1F))
                    .border(1.5.dp, Color(0xFF3B2D63), RoundedCornerShape(10.dp))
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
                Column {
                    Text("★ JOGO FAVORITO (POR TEMPO)", color = Color(0xFFFFD23F), fontSize = 10.sp, fontWeight = FontWeight.ExtraBold)
                    Text(favG?.title ?: "Jogue uma ROM para definir", color = Color.White, fontSize = 14.sp, fontWeight = FontWeight.Bold)
                    if (favG != null) {
                        Text(
                            "${if (favG.sys == "gbc") "Game Boy Color" else "Game Boy"} • ${formatPlaytime(favG.playedMs)}",
                            color = Color(0xFFA597CC),
                            fontSize = 11.sp
                        )
                    }
                }
            }

            // 6 Retro Badges
            val badges = listOf(
                Triple("🎮", "1º Cartucho", games.isNotEmpty()),
                Triple("📚", "Colecionador", games.size >= 5),
                Triple("⏱️", "Maratonista", mins >= 30),
                Triple("🏆", "Veterano", mins >= 120),
                Triple("🌈", "Era Colorida", games.any { it.sys == "gbc" }),
                Triple("★", "Curador", games.any { it.fav })
            )
            Row(
                modifier = Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                badges.forEach { (ic, nm, ok) ->
                    Column(
                        modifier = Modifier
                            .width(82.dp)
                            .clip(RoundedCornerShape(8.dp))
                            .background(if (ok) Color(0x28FFD23F) else Color(0xFF120D1F))
                            .border(1.5.dp, if (ok) Color(0xFFFFD23F) else Color(0xFF2B2147), RoundedCornerShape(8.dp))
                            .padding(vertical = 6.dp, horizontal = 4.dp),
                        horizontalAlignment = Alignment.CenterHorizontally
                    ) {
                        Text(ic, fontSize = 16.sp, modifier = Modifier.alpha(if (ok) 1f else 0.3f))
                        Text(nm, color = if (ok) Color.White else Color(0xFF7A6E9C), fontSize = 9.sp, fontWeight = FontWeight.Bold, maxLines = 1)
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
private fun SetPrimaryBtn(text: String, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(Brush.verticalGradient(listOf(Color(0xFF9A78E6), AccPurple)))
            .clickable { onClick() }
            .padding(vertical = 10.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(text, color = Color.White, fontWeight = FontWeight.ExtraBold, fontSize = 13.sp)
    }
}

@Composable
private fun SetActionBtn(text: String, modifier: Modifier, onClick: () -> Unit) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .background(Color(0xFF34285A))
            .clickable { onClick() }
            .padding(horizontal = 12.dp, vertical = 10.dp),
        contentAlignment = Alignment.Center
    ) {
        Text(text, color = Color(0xFFEFE9FF), fontWeight = FontWeight.Bold, fontSize = 12.sp, maxLines = 1)
    }
}

@Composable
private fun SetSegRow(label: String, options: List<String>, selected: Int, onSelect: (Int) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = Color(0xFFCFC4F0), fontSize = 12.sp, fontWeight = FontWeight.Bold)
        Row(
            modifier = Modifier
                .clip(RoundedCornerShape(12.dp))
                .background(Color(0xFF1B1330))
                .padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(3.dp)
        ) {
            options.forEachIndexed { idx, opt ->
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(9.dp))
                        .background(if (selected == idx) AccPurple else Color.Transparent)
                        .clickable { onSelect(idx) }
                        .padding(horizontal = 10.dp, vertical = 5.dp)
                ) {
                    Text(opt, color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                }
            }
        }
    }
}

@Composable
private fun SetSliderRow(label: String, value: Float, range: ClosedFloatingPointRange<Float>, onChange: (Float) -> Unit) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = Color(0xFFCFC4F0), fontSize = 12.sp, fontWeight = FontWeight.Bold)
        Slider(
            value = value,
            onValueChange = onChange,
            valueRange = range,
            modifier = Modifier.width(180.dp),
            colors = SliderDefaults.colors(thumbColor = Color(0xFF9A78E6), activeTrackColor = Color(0xFF9A78E6))
        )
    }
}
