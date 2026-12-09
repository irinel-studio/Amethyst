package com.irinelstudio.amethyst

import android.view.HapticFeedbackConstants
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlin.math.abs
import kotlin.math.min
import kotlin.math.roundToInt

@Composable
fun ControlsAndEditorOverlay(
    settings: AppSettings,
    isLandscape: Boolean,
    gamepadActive: Boolean,
    editMode: Boolean,
    fastForward: Boolean,
    recording: Boolean = false,
    linkActive: Boolean,
    activePlayer: Int,
    pipBitmap: ImageBitmap?,
    onSwitchPlayer: () -> Unit,
    onDirChange: (Int) -> Unit, // bits 0..3: R,L,U,D (1=pressed here)
    onBtnChange: (Int, Boolean) -> Unit, // bit 0=A, 1=B, 2=Sel, 3=Start, 4=R, 5=L, 6=X, 7=Y
    onSetFastForward: (Boolean) -> Unit,
    onToggleRecording: () -> Unit = {},
    onRewind: () -> Unit,
    onQuickSave: () -> Unit,
    onQuickLoad: () -> Unit,
    onOpenMenu: () -> Unit,
    isGba: Boolean = false,
    isSnes: Boolean = false,
    onSaveLayout: (Map<String, LayoutItem>) -> Unit,
    onCancelEdit: () -> Unit,
    editDraft: MutableMap<String, LayoutItem>,
    selectedEd: String,
    onSelectEd: (String) -> Unit
) {
    val density = LocalDensity.current
    val view = LocalView.current
    val simpleStyle = settings.btnStyle == 1
    var afHeld by remember { mutableStateOf(false) }
    LaunchedEffect(afHeld) {
        while (afHeld) {
            onBtnChange(0, true)
            delay(36)
            onBtnChange(0, false)
            delay(36)
        }
    }
    fun buzz() {
        if (settings.hap) view.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY)
    }
    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val wPx = with(density) { maxWidth.toPx() }
        val hPx = with(density) { maxHeight.toPx() }
        val baseC = if (isLandscape) {
            min(hPx * 0.124f, min(wPx * 0.074f, with(density) { 96.dp.toPx() })) * settings.sc
        } else {
            min(hPx * 0.068f, min(wPx * 0.145f, with(density) { 62.dp.toPx() })) * settings.sc
        }
        val baseB = if (isLandscape) {
            min(hPx * 0.21f, min(wPx * 0.125f, with(density) { 164.dp.toPx() })) * settings.sc
        } else {
            min(hPx * 0.105f, min(wPx * 0.20f, with(density) { 78.dp.toPx() })) * settings.sc
        }
        val hideTouch = !editMode && (!settings.pad || (settings.hideOnPad && gamepadActive))
        val alphaVal = if (editMode) 1f else if (hideTouch) 0f else settings.op
        val activeLay = settings.layoutFor(isLandscape)

        fun layOf(key: String): LayoutItem =
            if (editMode) editDraft[key] ?: LayoutItem() else activeLay[key] ?: LayoutItem()

        fun edMod(key: String, baseMod: Modifier): Modifier {
            val l = layOf(key)
            val tx = l.x / 100f * wPx
            val ty = l.y / 100f * hPx
            return baseMod
                .offset { IntOffset(tx.roundToInt(), ty.roundToInt()) }
                .graphicsLayer {
                    scaleX = l.s
                    scaleY = l.s
                    val itemAlpha = if (editMode) 1f else (l.a ?: settings.op)
                    if (itemAlpha < 0.99f) alpha = itemAlpha
                }
                .then(
                    if (editMode) {
                        val isSel = selectedEd == key
                        Modifier
                            .drawBehind {
                                drawRect(
                                    color = if (isSel) Color(0xFFFFD23F) else Color(0x88FFFFFF),
                                    style = Stroke(
                                        width = if (isSel) 5f else 3f,
                                        pathEffect = PathEffect.dashPathEffect(floatArrayOf(12f, 8f), 0f)
                                    )
                                )
                            }
                            .pointerInput(key, editMode) {
                                detectDragGestures(
                                    onDragStart = { onSelectEd(key) },
                                    onDrag = { change, dragAmount ->
                                        change.consume()
                                        val cur = editDraft[key] ?: LayoutItem()
                                        editDraft[key] = cur.copy(
                                            x = cur.x + dragAmount.x / wPx * 100f,
                                            y = cur.y + dragAmount.y / hPx * 100f
                                        )
                                    }
                                )
                            }
                    } else Modifier
                )
        }

        if (alphaVal > 0f) {
            // Sem .alpha() no container full-screen (evita offscreen FBO na GPU Mali; alpha aplicado por botão no graphicsLayer)
            Box(modifier = Modifier.fillMaxSize()) {
                // 3D D-Pad
                val dpSizeDp = with(density) { (baseC * 3f).toDp() }
                val dpBottomPad = if (isLandscape) 22.dp else 76.dp
                Dpad3D(
                    modifier = edMod(
                        "dp",
                        Modifier
                            .align(Alignment.BottomStart)
                            .padding(start = 18.dp, bottom = dpBottomPad)
                            .size(dpSizeDp)
                    ),
                    deadzonePct = settings.dz,
                    diagonal = settings.dpadDiagonal,
                    simpleStyle = simpleStyle,
                    editMode = editMode,
                    onDirMask = { m ->
                        if (m != 0) buzz()
                        onDirChange(m)
                    }
                )

                // B and A Buttons (respecting swapAB)
                // SNES: quatro botões em losango (X em cima, A à direita, B embaixo, Y à esquerda), um pouco menores.
                val faceB = if (isSnes) baseB * 0.82f else baseB
                val btnSizeDp = with(density) { faceB.toDp() }
                val portraitLift = if (isLandscape) 0.dp else 68.dp
                val bRight = with(density) { (faceB * 0.94f).toDp() } + 16.dp
                val bBottom = with(density) { (faceB * 0.19f).toDp() } + portraitLift
                val aBottom = if (isSnes) with(density) { (faceB * 0.93f).toDp() } + portraitLift
                              else with(density) { (faceB * 1.14f).toDp() } + portraitLift
                val leftLabel = if (settings.swapAB) "A" else "B"
                val leftBit = if (settings.swapAB) 0 else 1
                val rightLabel = if (settings.swapAB) "B" else "A"
                val rightBit = if (settings.swapAB) 1 else 0

                ActionButton3D(
                    label = leftLabel,
                    modifier = edMod(
                        "b",
                        Modifier
                            .align(Alignment.BottomEnd)
                            .padding(end = bRight, bottom = bBottom)
                            .size(btnSizeDp)
                    ),
                    simpleStyle = simpleStyle,
                    editMode = editMode,
                    onPressChange = {
                        if (it) buzz()
                        onBtnChange(leftBit, it)
                    }
                )

                ActionButton3D(
                    label = rightLabel,
                    modifier = edMod(
                        "a",
                        Modifier
                            .align(Alignment.BottomEnd)
                            .padding(end = 16.dp, bottom = aBottom)
                            .size(btnSizeDp)
                    ),
                    simpleStyle = simpleStyle,
                    editMode = editMode,
                    onPressChange = {
                        if (it) buzz()
                        onBtnChange(rightBit, it)
                    }
                )

                if (isSnes) {
                    val xBottom = with(density) { (faceB * 1.67f).toDp() } + portraitLift
                    val yRight = with(density) { (faceB * 1.88f).toDp() } + 16.dp
                    ActionButton3D(
                        label = "X",
                        modifier = edMod(
                            "x",
                            Modifier
                                .align(Alignment.BottomEnd)
                                .padding(end = bRight, bottom = xBottom)
                                .size(btnSizeDp)
                        ),
                        simpleStyle = simpleStyle,
                        editMode = editMode,
                        onPressChange = {
                            if (it) buzz()
                            onBtnChange(6, it)
                        }
                    )
                    ActionButton3D(
                        label = "Y",
                        modifier = edMod(
                            "y",
                            Modifier
                                .align(Alignment.BottomEnd)
                                .padding(end = yRight, bottom = aBottom)
                                .size(btnSizeDp)
                        ),
                        simpleStyle = simpleStyle,
                        editMode = editMode,
                        onPressChange = {
                            if (it) buzz()
                            onBtnChange(7, it)
                        }
                    )
                }

                if (settings.autoFireBtn || editMode) {
                    TopIconButton3D(
                        modifier = edMod(
                            "af",
                            Modifier
                                .align(Alignment.BottomEnd)
                                .padding(end = bRight + btnSizeDp * 0.25f, bottom = aBottom + btnSizeDp * 0.35f)
                                .size(44.dp)
                        ),
                        active = afHeld,
                        editMode = editMode,
                        onPressChanged = { down ->
                            if (editMode) {
                                if (!down) onSelectEd("af")
                            } else {
                                if (down) buzz()
                                afHeld = down
                            }
                        }
                    ) {
                        Text("AF", color = if (afHeld) Color(0xFFFFD23F) else Color(0xFFD5BEFF).t(), fontWeight = FontWeight.Black, fontSize = 12.sp)
                    }
                }

                // Select / Start (borda #555555 e botões movem juntos como um só)
                var ssPressed by remember { mutableIntStateOf(0) } // 0=none, 1=select, 2=start
                Box(
                    modifier = edMod(
                        "ss",
                        Modifier
                            .align(Alignment.BottomCenter)
                            .padding(bottom = 16.dp)
                    )
                ) {
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (simpleStyle) Color(0x18FFFFFF) else Color(0xFF2B2437).t(), RoundedCornerShape(999.dp))
                            .border(
                                if (simpleStyle) 1.5.dp else 2.dp,
                                if (simpleStyle) Color(0x55FFFFFF) else Color(0xFF555555),
                                RoundedCornerShape(999.dp)
                            )
                            .then(
                                if (!editMode) {
                                    Modifier.pointerInput(Unit) {
                                        awaitEachGesture {
                                            val d = awaitFirstDown(requireUnconsumed = false)
                                            fun pick(x: Float): Int = if (x < size.width / 2f) 1 else 2
                                            fun applyState(next: Int) {
                                                if (next == ssPressed) return
                                                if (ssPressed == 1) onBtnChange(2, false)
                                                if (ssPressed == 2) onBtnChange(3, false)
                                                ssPressed = next
                                                if (next != 0) buzz()
                                                if (next == 1) onBtnChange(2, true)
                                                if (next == 2) onBtnChange(3, true)
                                            }
                                            applyState(pick(d.position.x))
                                            while (true) {
                                                val ev = awaitPointerEvent()
                                                val ch = ev.changes.firstOrNull { it.id == d.id }
                                                if (ch == null || !ch.pressed) break
                                                ch.consume()
                                                applyState(pick(ch.position.x))
                                            }
                                            applyState(0)
                                        }
                                    }
                                } else Modifier
                            )
                            .padding(horizontal = 8.dp, vertical = 6.dp),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        PillButton3D("SELECT", ssPressed == 1, simpleStyle)
                        PillButton3D("START", ssPressed == 2, simpleStyle)
                    }
                }

                // Botões de ombro L / R (GBA e SNES)
                if (isGba || editMode) {
                    var lPressed by remember { mutableStateOf(false) }
                    var rPressed by remember { mutableStateOf(false) }
                    val trigW = (86f * settings.sc).coerceIn(68f, 118f).dp
                    val trigH = (40f * settings.sc).coerceIn(32f, 54f).dp
                    val lBotPad = dpBottomPad + dpSizeDp + 16.dp
                    val rBotPad = (if (isSnes) aBottom + btnSizeDp * 0.74f else aBottom) + btnSizeDp + 16.dp
                    Box(
                        modifier = edMod(
                            "l",
                            Modifier
                                .align(if (isLandscape) Alignment.TopStart else Alignment.BottomStart)
                                .padding(
                                    start = 14.dp,
                                    top = if (isLandscape) 74.dp else 0.dp,
                                    bottom = if (isLandscape) 0.dp else lBotPad
                                )
                        )
                            .then(
                                if (!editMode) {
                                    Modifier.pointerInput("lBtn") {
                                        awaitEachGesture {
                                            awaitFirstDown(requireUnconsumed = false)
                                            lPressed = true
                                            buzz()
                                            onBtnChange(5, true)
                                            while (true) {
                                                val ev = awaitPointerEvent()
                                                if (ev.changes.none { it.pressed }) break
                                            }
                                            lPressed = false
                                            onBtnChange(5, false)
                                        }
                                    }
                                } else Modifier
                            )
                    ) {
                        ShoulderButton3D("L", true, lPressed, simpleStyle, trigW, trigH)
                    }
                    Box(
                        modifier = edMod(
                            "r",
                            Modifier
                                .align(if (isLandscape) Alignment.TopEnd else Alignment.BottomEnd)
                                .padding(
                                    end = 14.dp,
                                    top = if (isLandscape) 74.dp else 0.dp,
                                    bottom = if (isLandscape) 0.dp else rBotPad
                                )
                        )
                            .then(
                                if (!editMode) {
                                    Modifier.pointerInput("rBtn") {
                                        awaitEachGesture {
                                            awaitFirstDown(requireUnconsumed = false)
                                            rPressed = true
                                            buzz()
                                            onBtnChange(4, true)
                                            while (true) {
                                                val ev = awaitPointerEvent()
                                                if (ev.changes.none { it.pressed }) break
                                            }
                                            rPressed = false
                                            onBtnChange(4, false)
                                        }
                                    }
                                } else Modifier
                            )
                    ) {
                        ShoulderButton3D("R", false, rPressed, simpleStyle, trigW, trigH)
                    }
                }

                // Link Local PiP Mini Screen (movable/resizable)
                if (linkActive && settings.linkPip) {
                    Box(
                        modifier = edMod(
                            "pip",
                            Modifier
                                .align(Alignment.TopStart)
                                .padding(top = 56.dp, start = 14.dp)
                                .size(96.dp, 86.dp)
                        )
                            .clip(RoundedCornerShape(8.dp))
                            .background(Color(0xFF0A0714).t())
                            .border(1.5.dp, Color(0xFF9A78E6).t(), RoundedCornerShape(8.dp))
                            .clickable(enabled = !editMode) { buzz(); onSwitchPlayer() }
                    ) {
                        if (pipBitmap != null) {
                            Image(pipBitmap, null, contentScale = ContentScale.FillBounds, modifier = Modifier.fillMaxSize())
                        }
                        Text(
                            if (activePlayer == 0) "P2" else "P1",
                            color = Color.White,
                            fontSize = 9.sp,
                            fontWeight = FontWeight.Bold,
                            modifier = Modifier
                                .align(Alignment.TopStart)
                                .padding(4.dp)
                                .background(Color(0xAA000000), RoundedCornerShape(4.dp))
                                .padding(horizontal = 5.dp, vertical = 1.dp)
                        )
                    }
                }

                // Top-Right Action Bar: Link Switch, Optional QuickSave/Load, Optional Rewind, Fast Forward (#ffb) & Menu (#mb)
                Row(
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .padding(top = 14.dp, end = 14.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    if (linkActive || editMode) {
                        TopIconButton3D(
                            modifier = edMod("sw", Modifier.size(44.dp)),
                            active = activePlayer == 1,
                            editMode = editMode,
                            onPressChanged = { down ->
                                if (!down) {
                                    if (!editMode) { buzz(); onSwitchPlayer() } else onSelectEd("sw")
                                }
                            }
                        ) {
                            Text(if (activePlayer == 0) "P1" else "P2", color = Color(0xFF4FF08A), fontWeight = FontWeight.Black, fontSize = 13.sp)
                        }
                    }
                    if (settings.qslBtn || editMode) {
                        TopIconButton3D(
                            modifier = edMod("qs", Modifier.size(44.dp)),
                            active = false,
                            editMode = editMode,
                            onPressChanged = { down ->
                                if (!down) {
                                    if (!editMode) { buzz(); onQuickSave() } else onSelectEd("qs")
                                }
                            }
                        ) {
                            Text("QS", color = Color(0xFF4FF08A), fontWeight = FontWeight.Black, fontSize = 12.sp)
                        }
                        TopIconButton3D(
                            modifier = edMod("ql", Modifier.size(44.dp)),
                            active = false,
                            editMode = editMode,
                            onPressChanged = { down ->
                                if (!down) {
                                    if (!editMode) { buzz(); onQuickLoad() } else onSelectEd("ql")
                                }
                            }
                        ) {
                            Text("QL", color = Color(0xFF7FD1FF), fontWeight = FontWeight.Black, fontSize = 12.sp)
                        }
                    }

                    if ((settings.rewindOn && settings.rwBtn) || editMode) {
                        TopIconButton3D(
                            modifier = edMod("rw", Modifier.size(44.dp)),
                            active = false,
                            editMode = editMode,
                            onPressChanged = { down ->
                                if (!down) {
                                    if (!editMode) { buzz(); onRewind() } else onSelectEd("rw")
                                }
                            }
                        ) {
                            Text("⏪", color = Color(0xFFD5BEFF).t(), fontWeight = FontWeight.Black, fontSize = 15.sp)
                        }
                    }

                    if (settings.recBtn || editMode) {
                        TopIconButton3D(
                            modifier = edMod("rec", Modifier.size(46.dp)),
                            active = recording,
                            editMode = editMode,
                            onPressChanged = { down ->
                                if (!down) {
                                    if (!editMode) { buzz(); onToggleRecording() } else onSelectEd("rec")
                                }
                            }
                        ) {
                            // Gravando: quadrado vermelho (parar). Parado: bolinha vermelha (gravar).
                            Canvas(modifier = Modifier.size(20.dp)) {
                                val red = Color(0xFFFF4D5E)
                                if (recording) {
                                    val s = size.width * 0.62f
                                    drawRoundRect(red, Offset((size.width - s) / 2f, (size.height - s) / 2f), Size(s, s), CornerRadius(s * 0.18f, s * 0.18f))
                                } else {
                                    drawCircle(Color(0xFF9A78E6).t(), radius = size.minDimension * 0.48f, style = androidx.compose.ui.graphics.drawscope.Stroke(width = size.minDimension * 0.1f))
                                    drawCircle(red.t(), radius = size.minDimension * 0.30f)
                                }
                            }
                        }
                    }

                    TopIconButton3D(
                        modifier = edMod("ffb", Modifier.size(46.dp)),
                        active = fastForward,
                        editMode = editMode,
                        onPressChanged = { down ->
                            if (editMode) {
                                if (!down) onSelectEd("ffb")
                            } else if (settings.ffHold) {
                                if (down) buzz()
                                onSetFastForward(down)
                            } else if (!down) {
                                buzz()
                                onSetFastForward(!fastForward)
                            }
                        }
                    ) {
                        Canvas(modifier = Modifier.size(22.dp)) {
                            val p = Path().apply {
                                moveTo(size.width * 0.56f, size.height * 0.06f)
                                lineTo(size.width * 0.16f, size.height * 0.56f)
                                lineTo(size.width * 0.44f, size.height * 0.56f)
                                lineTo(size.width * 0.36f, size.height * 0.94f)
                                lineTo(size.width * 0.84f, size.height * 0.40f)
                                lineTo(size.width * 0.55f, size.height * 0.40f)
                                close()
                            }
                            drawPath(p, if (fastForward) Color(0xFFFFD23F) else Color(0xFF9A78E6).t())
                        }
                    }

                    TopIconButton3D(
                        modifier = edMod("mb", Modifier.size(46.dp)),
                        active = false,
                        editMode = editMode,
                        onPressChanged = { down ->
                            if (!down) {
                                if (!editMode) { buzz(); onOpenMenu() } else onSelectEd("mb")
                            }
                        }
                    ) {
                        Canvas(modifier = Modifier.size(20.dp)) {
                            val bh = size.height * 0.16f
                            for (i in 0..2) {
                                val y = size.height * (0.16f + i * 0.27f)
                                drawRoundRect(Color(0xFF9A78E6).t(), Offset(0f, y), Size(size.width, bh), CornerRadius(99f, 99f))
                            }
                        }
                    }
                }
            }
        }

        // Layout Editor Floating Toolbar
        if (editMode) {
            val names = mapOf(
                "c" to "Tela do jogo",
                "dp" to "D-Pad",
                "a" to "Botão A",
                "b" to "Botão B",
                "l" to "Botão L (GBA)",
                "r" to "Botão R (GBA)",
                "ss" to "Select / Start",
                "af" to "Auto-Fire A",
                "sw" to "Trocar P1/P2",
                "pip" to "Tela P2",
                "qs" to "Quick Save",
                "ql" to "Quick Load",
                "rw" to "Rewind",
                "ffb" to "Turbo",
                "rec" to "Gravar vídeo",
                "mb" to "Menu"
            )
            val curScale = (editDraft[selectedEd]?.s ?: 1f)
            val curAlpha = (editDraft[selectedEd]?.a ?: settings.op)
            var barOffset by remember { mutableStateOf(Offset.Zero) }
            Column(
                modifier = Modifier
                    .align(Alignment.TopCenter)
                    .padding(top = 12.dp)
                    .offset { IntOffset(barOffset.x.roundToInt(), barOffset.y.roundToInt()) }
                    .widthIn(max = 580.dp)
                    .background(Color(0xF218112C).t(), RoundedCornerShape(18.dp))
                    .border(2.dp, Color(0xFF5D4894).t(), RoundedCornerShape(18.dp))
                    .padding(horizontal = 12.dp, vertical = 4.dp)
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    // Alça para arrastar a barra de configuração
                    Text(
                        "≡",
                        color = Color(0xFFFFD23F),
                        fontWeight = FontWeight.Black,
                        fontSize = 18.sp,
                        modifier = Modifier
                            .padding(horizontal = 4.dp)
                            .pointerInput("barDrag") {
                                detectDragGestures(
                                    onDrag = { change, dragAmount ->
                                        change.consume()
                                        barOffset += dragAmount
                                    }
                                )
                            }
                    )
                    Text(
                        names[selectedEd] ?: selectedEd,
                        color = Color(0xFFFFD23F),
                        fontWeight = FontWeight.ExtraBold,
                        fontSize = 12.sp
                    )
                    Slider(
                        value = curScale,
                        onValueChange = { nv ->
                            val cur = editDraft[selectedEd] ?: LayoutItem()
                            editDraft[selectedEd] = cur.copy(s = nv)
                        },
                        valueRange = 0.5f..1.8f,
                        modifier = Modifier.weight(1f),
                        colors = SliderDefaults.colors(thumbColor = Color(0xFFFFD23F), activeTrackColor = Color(0xFFFFD23F))
                    )
                    TextButton(onClick = {
                        editDraft.clear()
                    }) { Text("↺ Padrão", color = Color.White, fontSize = 12.sp) }
                    TextButton(onClick = onCancelEdit) { Text("✕", color = Color(0xFFFF5A76), fontSize = 14.sp) }
                    TextButton(onClick = { onSaveLayout(editDraft.toMap()) }) {
                        Text("✓ Salvar", color = Color(0xFF4FF08A), fontWeight = FontWeight.Bold, fontSize = 12.sp)
                    }
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Text("Opacidade", color = Color.White, fontSize = 12.sp)
                    Slider(
                        value = curAlpha,
                        onValueChange = { nv ->
                            val cur = editDraft[selectedEd] ?: LayoutItem()
                            editDraft[selectedEd] = cur.copy(a = nv)
                        },
                        valueRange = 0.2f..1f,
                        modifier = Modifier.weight(1f),
                        colors = SliderDefaults.colors(thumbColor = Color(0xFFFFD23F), activeTrackColor = Color(0xFFFFD23F))
                    )
                    Text("${(curAlpha * 100).toInt()}%", color = Color.White, fontSize = 12.sp)
                }
            }
        }
    }
}

@Composable
private fun Dpad3D(
    modifier: Modifier,
    deadzonePct: Int,
    diagonal: Boolean,
    simpleStyle: Boolean,
    editMode: Boolean,
    onDirMask: (Int) -> Unit
) {
    var mask by remember { mutableIntStateOf(0) }
    val rxTarget = (if ((mask and 4) != 0) 1f else 0f) - (if ((mask and 8) != 0) 1f else 0f)
    val ryTarget = (if ((mask and 1) != 0) 1f else 0f) - (if ((mask and 2) != 0) 1f else 0f)
    val pressedTarget = if (mask != 0) 1f else 0f

    val rx by animateFloatAsState(rxTarget, tween(70), label = "rx")
    val ry by animateFloatAsState(ryTarget, tween(70), label = "ry")
    val pr by animateFloatAsState(pressedTarget, tween(70), label = "pr")

    Box(
        modifier = modifier.then(
            if (!editMode) {
                Modifier.pointerInput(deadzonePct, diagonal) {
                    awaitEachGesture {
                        val down = awaitFirstDown(requireUnconsumed = false)
                        fun update(pos: Offset) {
                            val w = size.width.toFloat()
                            val h = size.height.toFloat()
                            val dx = pos.x - w / 2f
                            val dy = pos.y - h / 2f
                            val z = w * (deadzonePct / 100f)
                            val ax = abs(dx)
                            val ay = abs(dy)
                            var m = 0
                            if (maxOf(ax, ay) > z) {
                                // Eixo horizontal/vertical ativo conforme o dedo; na diagonal só quando
                                // o eixo secundário passa de ~41% do principal (setor de 45°, tan 22,5°).
                                val useH: Boolean
                                val useV: Boolean
                                if (diagonal) {
                                    useH = ax > z && ax >= ay * 0.414f
                                    useV = ay > z && ay >= ax * 0.414f
                                } else {
                                    useH = ax >= ay
                                    useV = ay > ax
                                }
                                if (useH) m = m or (if (dx > 0f) 1 else 2)
                                if (useV) m = m or (if (dy > 0f) 8 else 4)
                            }
                            if (m != mask) {
                                mask = m
                                onDirMask(m)
                            }
                        }
                        update(down.position)
                        while (true) {
                            val ev = awaitPointerEvent()
                            val ch = ev.changes.firstOrNull { it.id == down.id }
                            if (ch == null || !ch.pressed) break
                            ch.consume()
                            update(ch.position)
                        }
                        mask = 0
                        onDirMask(0)
                    }
                }
            } else Modifier
        )
    ) {
        if (simpleStyle) {
            val triPath = remember { Path() }
            Canvas(modifier = Modifier.fillMaxSize()) {
                val w = size.width
                val h = size.height
                val arm = w / 3f
                val r = arm * 0.25f
                drawRoundRect(Color(0x22FFFFFF), Offset(w * 0.333f, 0f), Size(w * 0.334f, h), CornerRadius(r))
                drawRoundRect(Color(0x22FFFFFF), Offset(0f, h * 0.333f), Size(w, h * 0.334f), CornerRadius(r))
                drawRoundRect(Color(0x66FFFFFF), Offset(w * 0.333f, 0f), Size(w * 0.334f, h), CornerRadius(r), style = Stroke(width = 2.5f))
                drawRoundRect(Color(0x66FFFFFF), Offset(0f, h * 0.333f), Size(w, h * 0.334f), CornerRadius(r), style = Stroke(width = 2.5f))
                fun tri(cx: Float, cy: Float, active: Boolean, dir: Int) {
                    val s = arm * 0.2f
                    triPath.reset()
                    when (dir) {
                        0 -> { triPath.moveTo(cx, cy - s); triPath.lineTo(cx + s, cy + s); triPath.lineTo(cx - s, cy + s) }
                        1 -> { triPath.moveTo(cx, cy + s); triPath.lineTo(cx + s, cy - s); triPath.lineTo(cx - s, cy - s) }
                        2 -> { triPath.moveTo(cx - s, cy); triPath.lineTo(cx + s, cy - s); triPath.lineTo(cx + s, cy + s) }
                        else -> { triPath.moveTo(cx + s, cy); triPath.lineTo(cx - s, cy - s); triPath.lineTo(cx - s, cy + s) }
                    }
                    triPath.close()
                    drawPath(triPath, if (active) Color(0xFFFFFFFF) else Color(0x88FFFFFF))
                }
                tri(w * 0.5f, arm * 0.5f, (mask and 4) != 0, 0)
                tri(w * 0.5f, arm * 2.5f, (mask and 8) != 0, 1)
                tri(arm * 0.5f, h * 0.5f, (mask and 2) != 0, 2)
                tri(arm * 2.5f, h * 0.5f, (mask and 1) != 0, 3)
            }
        } else {
        val bezelBrush = remember(AmyTheme.id) { Brush.verticalGradient(listOf(Color(0xFF4B3A7C).t(), Color(0xFF2A1F47).t())) }
        val capBrushNormal = remember(AmyTheme.id) { Brush.verticalGradient(listOf(Color(0xFF9A76DC).t(), Color(0xFF6A46AC).t(), Color(0xFF583A94).t())) }
        val capBrushPressed = remember(AmyTheme.id) { Brush.verticalGradient(listOf(Color(0xFF7D5EC0).t(), Color(0xFF51358A).t())) }
        val sheenBrush = remember { Brush.verticalGradient(listOf(Color(0x44FFFFFF), Color(0x00FFFFFF))) }
        val edgeBrush = remember { Brush.verticalGradient(listOf(Color(0x88FFFFFF), Color(0x00FFFFFF), Color(0x55000000))) }

        // Cruz robusta (braços grossos) como união de dois retângulos arredondados.
        // grow > 0 expande, grow < 0 encolhe; dy desloca para baixo (profundidade).
        fun crossPath(c: Float, full: Float, grow: Float, dy: Float): Path {
            val t = full * 0.40f + grow * 2f
            val len = full + grow * 2f
            val r = CornerRadius(t * 0.34f)
            val v = Path().apply {
                addRoundRect(RoundRect(c - t / 2f, c - len / 2f + dy, c + t / 2f, c + len / 2f + dy, r))
            }
            val h = Path().apply {
                addRoundRect(RoundRect(c - len / 2f, c - t / 2f + dy, c + len / 2f, c + t / 2f + dy, r))
            }
            return Path.combine(PathOperation.Union, v, h)
        }

        // Base 3D: moldura, poço escuro e lateral extrudada (profundidade)
        Canvas(modifier = Modifier.fillMaxSize()) {
            val pad = size.width * 0.06f
            val full = size.width - pad * 2f
            val c = size.width / 2f
            val bezel = crossPath(c, full, full * 0.04f, 0f)
            drawPath(bezel, bezelBrush)
            drawPath(bezel, Color(0xFF5A478F).t(), style = Stroke(width = 2.dp.toPx()))
            drawPath(crossPath(c, full, full * 0.015f, 0f), Color(0xFF130E1F).t())
            val depth = full * (0.055f - pr * 0.02f)
            drawPath(crossPath(c, full, 0f, depth), Color(0xFF1E1438).t())
            drawPath(crossPath(c, full, 0f, depth * 0.55f), Color(0xFF2B1D4D).t())
        }

        // Tampa roxa elevada (animada via GPU), mesma linguagem dos botões de ação
        Canvas(
            modifier = Modifier
                .fillMaxSize()
                .graphicsLayer {
                    val e = size.width / 3f * 0.12f
                    translationX = ry * e * 0.2f
                    translationY = e * (-0.75f + pr * 0.55f) - rx * e * 0.2f
                    rotationX = rx * 12f
                    rotationY = ry * 12f
                    cameraDistance = 12f * density
                }
        ) {
            val pad = size.width * 0.06f
            val full = size.width - pad * 2f
            val c = size.width / 2f
            val t = full * 0.40f
            val cap = crossPath(c, full, 0f, 0f)
            drawPath(cap, if (pr > 0.5f) capBrushPressed else capBrushNormal)
            drawPath(crossPath(c, full, -full * 0.05f, 0f), sheenBrush)
            drawPath(cap, edgeBrush, style = Stroke(width = 2.5.dp.toPx()))

            // Centro afundado
            val dishR = t * 0.34f
            drawCircle(
                Brush.radialGradient(listOf(Color(0xFF3F2A70).t(), Color(0xFF7A56BE).t()), Offset(c, c), dishR),
                radius = dishR,
                center = Offset(c, c)
            )
            drawCircle(Color(0x55000000), radius = dishR, center = Offset(c, c), style = Stroke(width = 1.5.dp.toPx()))

            // Setas em relevo (escuras; claras quando ativas)
            val sh = 1.5.dp.toPx()
            fun tri(tx: Float, ty: Float, active: Boolean, dir: Int) {
                val s = t * 0.2f
                fun shape(ox: Float, oy: Float): Path = Path().apply {
                    val x = tx + ox
                    val y = ty + oy
                    when (dir) {
                        0 -> { moveTo(x, y - s); lineTo(x + s, y + s); lineTo(x - s, y + s) } // U
                        1 -> { moveTo(x, y + s); lineTo(x + s, y - s); lineTo(x - s, y - s) } // D
                        2 -> { moveTo(x - s, y); lineTo(x + s, y - s); lineTo(x + s, y + s) } // L
                        else -> { moveTo(x + s, y); lineTo(x - s, y - s); lineTo(x - s, y + s) } // R
                    }
                    close()
                }
                drawPath(shape(0f, sh), Color(0x55FFFFFF))
                drawPath(shape(0f, 0f), if (active) Color(0xFFF3EAFF).t() else Color(0xFF23183A).t())
            }
            val d = full * 0.335f
            tri(c, c - d, (mask and 4) != 0, 0)
            tri(c, c + d, (mask and 8) != 0, 1)
            tri(c - d, c, (mask and 2) != 0, 2)
            tri(c + d, c, (mask and 1) != 0, 3)
        }
        }
    }
}

@Composable
private fun ActionButton3D(
    label: String,
    modifier: Modifier,
    simpleStyle: Boolean,
    editMode: Boolean,
    onPressChange: (Boolean) -> Unit
) {
    var pressed by remember { mutableStateOf(false) }

    val baseTouchMod = if (!editMode) {
        Modifier.pointerInput(Unit) {
            awaitEachGesture {
                val d = awaitFirstDown(requireUnconsumed = false)
                pressed = true
                onPressChange(true)
                while (true) {
                    val ev = awaitPointerEvent()
                    val ch = ev.changes.firstOrNull { it.id == d.id }
                    if (ch == null || !ch.pressed) break
                    ch.consume()
                }
                pressed = false
                onPressChange(false)
            }
        }
    } else Modifier

    if (simpleStyle) {
        Box(
            modifier = modifier
                .clip(CircleShape)
                .background(if (pressed) Color(0x48FFFFFF) else Color(0x20FFFFFF))
                .border(1.5.dp, Color(0x70FFFFFF), CircleShape)
                .then(baseTouchMod),
            contentAlignment = Alignment.Center
        ) {
            Text(
                label,
                color = Color(0xDDFFFFFF),
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.Monospace,
                fontSize = 24.sp
            )
        }
        return
    }

    Raised3D(
        modifier = modifier.then(baseTouchMod),
        shape = CircleShape,
        pressed = pressed,
        borderWidth = 3.dp
    ) {
        Text(
            label,
            color = Color(0xFF23183A).t(),
            fontWeight = FontWeight.Black,
            fontFamily = FontFamily.Monospace,
            fontSize = 24.sp
        )
    }
}

/**
 * Superfície 3D compartilhada por todos os botões: moldura escura com borda roxa,
 * lateral extrudada (profundidade) e tampa roxa com brilho, igual ao D-pad.
 */
@Composable
private fun Raised3D(
    modifier: Modifier,
    shape: androidx.compose.ui.graphics.Shape,
    pressed: Boolean,
    active: Boolean = false,
    inset: Float = 0.84f,
    depth: Float = 0.07f,
    borderWidth: androidx.compose.ui.unit.Dp = 2.5.dp,
    content: @Composable androidx.compose.foundation.layout.BoxScope.() -> Unit
) {
    val ty by animateFloatAsState(if (pressed) 0.04f else -0.05f, tween(60), label = "raised")
    val wellBrush = remember(AmyTheme.id) { Brush.radialGradient(listOf(Color(0xFF1B1428).t(), Color(0xFF0D0914).t())) }
    val borderBrush = remember(active, AmyTheme.id) {
        Brush.verticalGradient(
            if (active) listOf(Color(0xFFFFD23F), Color(0xFFB8901F))
            else listOf(Color(0xFF4B3A7C).t(), Color(0xFF2A1F47).t())
        )
    }
    val capNormal = remember(AmyTheme.id) { Brush.verticalGradient(listOf(Color(0xFF9A76DC).t(), Color(0xFF6A46AC).t(), Color(0xFF583A94).t())) }
    val capPressed = remember(AmyTheme.id) { Brush.verticalGradient(listOf(Color(0xFF7D5EC0).t(), Color(0xFF51358A).t())) }
    val capActive = remember(AmyTheme.id) { Brush.verticalGradient(listOf(Color(0xFFB08AF0).t(), Color(0xFF7D5EC0).t(), Color(0xFF6A46AC).t())) }
    val sheen = remember { Brush.verticalGradient(listOf(Color(0x44FFFFFF), Color(0x00FFFFFF))) }
    val edge = remember { Brush.verticalGradient(listOf(Color(0x88FFFFFF), Color(0x00FFFFFF), Color(0x55000000))) }
    val cap = when {
        pressed -> capPressed
        active -> capActive
        else -> capNormal
    }
    Box(
        modifier = modifier
            .clip(shape)
            .background(wellBrush)
            .border(borderWidth, borderBrush, shape),
        contentAlignment = Alignment.Center
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize(inset)
                .graphicsLayer { translationY = size.height * depth }
                .clip(shape)
                .background(Color(0xFF1E1438).t())
        )
        Box(
            modifier = Modifier
                .fillMaxSize(inset)
                .graphicsLayer { translationY = size.height * depth * 0.55f }
                .clip(shape)
                .background(Color(0xFF2B1D4D).t())
        )
        Box(
            modifier = Modifier
                .fillMaxSize(inset)
                .graphicsLayer { translationY = size.height * ty }
                .clip(shape)
                .background(cap)
                .border(1.5.dp, edge, shape),
            contentAlignment = Alignment.Center
        ) {
            Box(
                modifier = Modifier
                    .fillMaxSize(0.86f)
                    .clip(shape)
                    .background(sheen)
            )
            content()
        }
    }
}

@Composable
private fun ShoulderButton3D(
    label: String,
    isLeft: Boolean,
    pressed: Boolean,
    simpleStyle: Boolean,
    width: androidx.compose.ui.unit.Dp = 86.dp,
    height: androidx.compose.ui.unit.Dp = 40.dp
) {
    val shape = RoundedCornerShape(
        topStart = if (isLeft) 18.dp else 10.dp,
        topEnd = if (isLeft) 10.dp else 18.dp,
        bottomStart = 12.dp,
        bottomEnd = 12.dp
    )
    val innerShape = RoundedCornerShape(
        topStart = if (isLeft) 14.dp else 7.dp,
        topEnd = if (isLeft) 7.dp else 14.dp,
        bottomStart = 9.dp,
        bottomEnd = 9.dp
    )
    if (simpleStyle) {
        Box(
            modifier = Modifier
                .size(width = width, height = height)
                .clip(shape)
                .background(if (pressed) Color(0x48FFFFFF) else Color(0x20FFFFFF))
                .border(1.5.dp, Color(0x70FFFFFF), shape),
            contentAlignment = Alignment.Center
        ) {
            Text(
                label,
                color = Color(0xDDFFFFFF),
                fontWeight = FontWeight.Bold,
                fontFamily = FontFamily.Monospace,
                fontSize = 16.sp
            )
        }
        return
    }
    Raised3D(
        modifier = Modifier.size(width = width, height = height),
        shape = shape,
        pressed = pressed,
        inset = 0.86f
    ) {
        Text(
            label,
            color = Color(0xFF23183A).t(),
            fontWeight = FontWeight.Black,
            fontFamily = FontFamily.Monospace,
            fontSize = 15.sp
        )
    }
}

@Composable
private fun PillButton3D(
    label: String,
    pressed: Boolean,
    simpleStyle: Boolean
) {
    if (simpleStyle) {
        Box(
            modifier = Modifier
                .clip(RoundedCornerShape(999.dp))
                .background(if (pressed) Color(0x45FFFFFF) else Color(0x20FFFFFF))
                .border(1.dp, Color(0x66FFFFFF), RoundedCornerShape(999.dp))
                .padding(horizontal = 14.dp, vertical = 6.dp),
            contentAlignment = Alignment.Center
        ) {
            Text(label, color = Color(0xDDFFFFFF), fontWeight = FontWeight.Bold, fontSize = 10.sp)
        }
        return
    }
    Raised3D(
        modifier = Modifier.size(width = 70.dp, height = 30.dp),
        shape = RoundedCornerShape(999.dp),
        pressed = pressed,
        inset = 0.88f,
        borderWidth = 2.dp
    ) {
        Text(label, color = Color(0xFF23183A).t(), fontWeight = FontWeight.Black, fontSize = 10.sp)
    }
}

@Composable
private fun TopIconButton3D(
    modifier: Modifier,
    active: Boolean,
    editMode: Boolean,
    onPressChanged: (Boolean) -> Unit,
    content: @Composable () -> Unit
) {
    var down by remember { mutableStateOf(false) }
    Raised3D(
        modifier = modifier.pointerInput(editMode, active) {
            awaitEachGesture {
                awaitFirstDown(requireUnconsumed = false)
                down = true
                onPressChanged(true)
                while (true) {
                    val ev = awaitPointerEvent()
                    if (ev.changes.all { !it.pressed }) break
                }
                down = false
                onPressChanged(false)
            }
        },
        shape = RoundedCornerShape(12.dp),
        pressed = down,
        active = active,
        inset = 0.88f,
        borderWidth = 2.dp
    ) {
        content()
    }
}
