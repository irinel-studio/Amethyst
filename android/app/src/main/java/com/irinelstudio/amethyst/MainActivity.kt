package com.irinelstudio.amethyst

import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas as AndroidCanvas
import android.graphics.Color as AndroidColor
import android.graphics.Paint
import android.net.Uri
import android.opengl.GLSurfaceView
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.provider.MediaStore
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.documentfile.provider.DocumentFile
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.io.FileOutputStream
import kotlin.math.roundToInt

class MainActivity : ComponentActivity() {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private lateinit var storage: AmethystStorage
    private var glView: GLSurfaceView? = null

    private var games by mutableStateOf<List<GameMeta>>(emptyList())
    private var settings by mutableStateOf(AppSettings())
    private var profile by mutableStateOf(ProfileData())

    private var hubMode by mutableStateOf(true)
    private var sysFilter by mutableStateOf("*")
    private var gridView by mutableStateOf(false)
    private var selectedGameId by mutableStateOf<String?>(null)

    private var inGame by mutableStateOf(false)
    private var running by mutableStateOf(false)
    private var pausedMenu by mutableStateOf(false)
    private var profileOpen by mutableStateOf(false)
    private var editMode by mutableStateOf(false)
    private var fastForward by mutableStateOf(false)
    private var fpsText by mutableIntStateOf(60)
    private var toastText by mutableStateOf("")

    private var activeGame: GameMeta? = null
    private var sessionStartMs = 0L

    private val editDraft = mutableStateMapOf<String, LayoutItem>()
    private var selectedEd by mutableStateOf("dp")

    // Input state: bitmask where 1 = pressed
    private var touchDirs = 0
    private var touchBtns = 0
    private var gpDirs = 0
    private var gpBtns = 0

    private val pickFiles = registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris ->
        if (uris.isNotEmpty()) importUris(uris)
    }

    private val pickFolder = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { treeUri ->
        if (treeUri != null) importFolder(treeUri)
    }

    private val pickProfilePhoto = registerForActivityResult(ActivityResultContracts.GetContent()) { uri ->
        if (uri != null) saveProfilePhoto(uri)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        storage = AmethystStorage(this)
        games = storage.loadGames()
        settings = storage.loadSettings()
        profile = storage.loadProfile()
        NativeCore.setDmgPalette(settings.pal)

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                when {
                    editMode -> editMode = false
                    profileOpen -> profileOpen = false
                    pausedMenu -> resumeFromMenu()
                    inGame -> pauseGame()
                    !hubMode -> hubMode = true
                    else -> {
                        isEnabled = false
                        onBackPressedDispatcher.onBackPressed()
                        isEnabled = true
                    }
                }
            }
        })

        setContent {
            LaunchedEffect(toastText) {
                if (toastText.isNotEmpty()) {
                    delay(3200)
                    toastText = ""
                }
            }

            Box(modifier = Modifier.fillMaxSize().background(Color(0xFF07050D))) {
                // Game View (always kept when inGame or editMode)
                if (inGame || editMode) {
                    BoxWithConstraints(modifier = Modifier.fillMaxSize().background(Color(0xFF0A0714))) {
                        val density = LocalDensity.current
                        val wPx = with(density) { maxWidth.toPx() }
                        val hPx = with(density) { maxHeight.toPx() }
                        val scrLay = if (editMode) editDraft["c"] ?: LayoutItem() else settings.lay["c"] ?: LayoutItem()

                        val screenMod = if (settings.fit == 1) {
                            Modifier.fillMaxSize()
                        } else {
                            val boxAspect = if (hPx > 0f) wPx / hPx else 1.111f
                            if (boxAspect > 160f / 144f) {
                                Modifier.fillMaxHeight().aspectRatio(160f / 144f)
                            } else {
                                Modifier.fillMaxWidth().aspectRatio(160f / 144f)
                            }
                        }

                        GameGlSurface(
                            modifier = screenMod
                                .align(Alignment.Center)
                                .offset {
                                    IntOffset(
                                        (scrLay.x / 100f * wPx).roundToInt(),
                                        (scrLay.y / 100f * hPx).roundToInt()
                                    )
                                }
                                .graphicsLayer { scaleX = scrLay.s; scaleY = scrLay.s },
                            getSettings = { settings },
                            getRunning = { running },
                            getFastForward = { fastForward },
                            onFpsUpdate = { fpsText = it },
                            onAutoSaveSram = { persistSram(false) },
                            onViewReady = { glView = it }
                        )

                        if (settings.sfps && inGame) {
                            Text(
                                "$fpsText FPS",
                                color = Color(0xFF4FF08A),
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.Bold,
                                fontSize = 11.sp,
                                modifier = Modifier
                                    .align(Alignment.TopStart)
                                    .padding(14.dp)
                                    .background(Color(0xB80C0818), RoundedCornerShape(999.dp))
                                    .padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }

                        ControlsAndEditorOverlay(
                            settings = settings,
                            editMode = editMode,
                            fastForward = fastForward,
                            onDirChange = { mask ->
                                val prev = touchDirs
                                touchDirs = mask
                                if ((mask and prev.inv()) != 0) vibrateTap()
                                pushInput()
                            },
                            onBtnChange = { bit, down ->
                                val prev = touchBtns
                                touchBtns = if (down) (touchBtns or (1 shl bit)) else (touchBtns and (1 shl bit).inv())
                                if (down && ((prev ushr bit) and 1) == 0) vibrateTap()
                                pushInput()
                            },
                            onToggleFastForward = { fastForward = !fastForward },
                            onOpenMenu = { pauseGame() },
                            onSaveLayout = { newLay ->
                                updateSettings(settings.copy(lay = newLay))
                                editMode = false
                                showToast("Layout salvo")
                            },
                            onCancelEdit = { editMode = false },
                            editDraft = editDraft,
                            selectedEd = selectedEd,
                            onSelectEd = { selectedEd = it }
                        )
                    }
                }

                // Home / Launcher (visible when not inGame and not editMode)
                if (!inGame && !editMode) {
                    AmethystHomeScreen(
                        games = games,
                        profile = profile,
                        hubMode = hubMode,
                        sysFilter = sysFilter,
                        gridView = gridView,
                        selectedGameId = selectedGameId,
                        onOpenHub = { hubMode = true },
                        onSelectConsole = { sys ->
                            sysFilter = sys
                            hubMode = false
                        },
                        onToggleGrid = { gridView = !gridView },
                        onOpenSettings = { pausedMenu = true },
                        onOpenProfile = { profileOpen = true },
                        onSelectGame = { selectedGameId = it.id },
                        onLaunchGame = { launchGame(it) },
                        onToggleFav = { g ->
                            val updated = games.map { if (it.id == g.id) it.copy(fav = !it.fav) else it }
                            games = updated
                            storage.saveGames(updated)
                        },
                        onRefreshMeta = { g ->
                            showToast("Buscando capa e informações...")
                            scope.launch {
                                val res = MetadataScraper.scrape(g, storage, true)
                                val updated = games.map { if (it.id == res.id) res else it }
                                games = updated
                                storage.saveGames(updated)
                            }
                        },
                        onDeleteGame = { g ->
                            storage.deleteGameFiles(g)
                            val updated = games.filterNot { it.id == g.id }
                            games = updated
                            storage.saveGames(updated)
                        }
                    )
                }

                if (pausedMenu && !editMode) {
                    SettingsModal(
                        inGame = inGame,
                        fastForward = fastForward,
                        settings = settings,
                        onUpdateSettings = { ns -> updateSettings(ns) },
                        onClose = { resumeFromMenu() },
                        onSaveState = {
                            val key = activeGame?.sramKey ?: ""
                            val st = NativeCore.saveState()
                            if (key.isNotEmpty() && st != null) {
                                storage.saveState(key, st)
                                showToast("Estado salvo")
                            }
                        },
                        onLoadState = {
                            val key = activeGame?.sramKey ?: ""
                            val st = storage.loadState(key)
                            if (st != null && NativeCore.loadState(st)) {
                                showToast("Estado carregado")
                                resumeFromMenu()
                            } else {
                                showToast("Nenhum estado salvo")
                            }
                        },
                        onToggleFastForward = { fastForward = !fastForward },
                        onResetGame = {
                            NativeCore.reset()
                            activeGame?.let { g ->
                                storage.loadSram(g.sramKey)?.let { NativeCore.setSram(it) }
                            }
                            resumeFromMenu()
                        },
                        onExitToHome = { exitToHome() },
                        onEditLayout = {
                            pausedMenu = false
                            editDraft.clear()
                            editDraft.putAll(settings.lay)
                            selectedEd = "dp"
                            editMode = true
                        },
                        onPickFolder = { pickFolder.launch(null) },
                        onPickFiles = { pickFiles.launch(arrayOf("*/*")) },
                        onClearStates = {
                            storage.clearAllStates()
                            showToast("Estados salvos limpos")
                        },
                        onResetDefaults = {
                            updateSettings(AppSettings())
                            showToast("Padrões restaurados")
                        }
                    )
                }

                if (profileOpen) {
                    ProfileModal(
                        profile = profile,
                        games = games,
                        onUpdateProfile = { np ->
                            profile = np
                            storage.saveProfile(np)
                        },
                        onPickPhoto = { pickProfilePhoto.launch("image/*") },
                        onExportPng = { totMs, lv, rank, favG ->
                            exportTrainerCardPng(totMs, lv, rank, favG)
                        },
                        onClose = { profileOpen = false }
                    )
                }

                if (toastText.isNotEmpty()) {
                    Text(
                        toastText,
                        color = Color.White,
                        fontWeight = FontWeight.Bold,
                        fontSize = 12.sp,
                        modifier = Modifier
                            .align(Alignment.TopCenter)
                            .padding(top = 16.dp)
                            .background(Color(0xFF2A1F45), RoundedCornerShape(999.dp))
                            .padding(horizontal = 16.dp, vertical = 8.dp)
                    )
                }
            }
        }

        applyFullscreen()
    }

    private fun pushInput() {
        val d = touchDirs or gpDirs
        val b = touchBtns or gpBtns
        NativeCore.setInput(d.inv() and 15, b.inv() and 15)
    }

    private fun vibrateTap() {
        if (!settings.hap) return
        try {
            val vib = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                (getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as VibratorManager).defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                getSystemService(Context.VIBRATOR_SERVICE) as Vibrator
            }
            vib.vibrate(VibrationEffect.createOneShot(10L, VibrationEffect.DEFAULT_AMPLITUDE))
        } catch (_: Exception) {}
    }

    private fun updateSettings(ns: AppSettings) {
        val audioChanged = ns.lat != settings.lat
        settings = ns
        storage.saveSettings(ns)
        NativeCore.setDmgPalette(ns.pal)
        if (inGame && audioChanged) {
            NativeCore.startAudio(ns.lat)
        }
    }

    private fun launchGame(g: GameMeta) {
        val rom = storage.loadRomBytes(g.id)
        if (rom == null) {
            showToast("ROM não encontrada. Adicione novamente.")
            return
        }
        NativeCore.loadRom(rom, settings.sysm)
        storage.loadSram(g.sramKey)?.let { NativeCore.setSram(it) }
        NativeCore.startAudio(settings.lat)
        NativeCore.setAudioPaused(false)
        activeGame = g
        sessionStartMs = System.currentTimeMillis()
        inGame = true
        running = true
        pausedMenu = false
        fastForward = false
        touchDirs = 0
        touchBtns = 0
        pushInput()
    }

    private fun pauseGame() {
        if (!inGame) return
        running = false
        NativeCore.setAudioPaused(true)
        persistPlaySession(captureCover = true)
        if (settings.asv != 0) persistSram(true)
        pausedMenu = true
    }

    private fun resumeFromMenu() {
        pausedMenu = false
        if (!inGame) return
        sessionStartMs = System.currentTimeMillis()
        NativeCore.setAudioPaused(false)
        running = true
    }

    private fun exitToHome() {
        running = false
        NativeCore.setAudioPaused(true)
        NativeCore.stopAudio()
        persistPlaySession(captureCover = true)
        if (settings.asv != 0) persistSram(true)
        pausedMenu = false
        inGame = false
        fastForward = false
        activeGame = null
    }

    private fun persistSram(force: Boolean) {
        val g = activeGame ?: return
        val sram = NativeCore.getSramIfDirty(force) ?: return
        storage.saveSram(g.sramKey, sram)
    }

    private fun persistPlaySession(captureCover: Boolean) {
        val g = activeGame ?: return
        val delta = if (sessionStartMs > 0L) (System.currentTimeMillis() - sessionStartMs).coerceAtLeast(0L) else 0L
        sessionStartMs = 0L
        var cov = g.coverPath
        if (captureCover && delta > 2000L && cov.isEmpty()) {
            NativeCore.captureRgba()?.let { rgba ->
                storage.saveScreenshotCover(g.id, rgba)?.let { cov = it }
            }
        }
        val updatedGame = g.copy(
            playedMs = g.playedMs + delta,
            date = System.currentTimeMillis(),
            coverPath = cov
        )
        activeGame = updatedGame
        val list = games.map { if (it.id == updatedGame.id) updatedGame else it }
        games = list
        storage.saveGames(list)
    }

    private fun importFolder(treeUri: Uri) {
        val doc = DocumentFile.fromTreeUri(this, treeUri) ?: return
        val files = doc.listFiles().filter { it.isFile }
        importDocumentFiles(files)
    }

    private fun importUris(uris: List<Uri>) {
        val docs = uris.mapNotNull { DocumentFile.fromSingleUri(this, it) }
        importDocumentFiles(docs)
    }

    private fun importDocumentFiles(docs: List<DocumentFile>) {
        scope.launch {
            val added = mutableListOf<GameMeta>()
            var lastSys = sysFilter
            val curList = games.toMutableList()
            withContext(Dispatchers.IO) {
                for (df in docs) {
                    val name = df.name ?: continue
                    val ext = name.substringAfterLast('.', "").lowercase()
                    if (ext != "gb" && ext != "gbc") continue
                    val bytes = contentResolver.openInputStream(df.uri)?.use { it.readBytes() } ?: continue
                    if (bytes.size < 0x150) continue
                    if (bytes[0] == 0x50.toByte() && bytes[1] == 0x4B.toByte()) continue
                    val isCgb = (bytes[0x143].toInt() and 0x80) != 0
                    val sid = if (isCgb) "gbc" else "gb"
                    val title = RomHeader.origTitle(bytes, name)
                    val id = "$title:${bytes.size}"
                    val sramKey = "gb:" + RomHeader.rawHeader(bytes).ifEmpty { title }
                    storage.saveRomBytes(id, bytes)
                    val existing = curList.indexOfFirst { it.id == id }
                    val rec = if (existing >= 0) curList[existing] else GameMeta(
                        id = id,
                        title = title,
                        sys = sid,
                        cgb = isCgb,
                        size = bytes.size,
                        date = System.currentTimeMillis(),
                        sramKey = sramKey
                    )
                    if (existing < 0) curList.add(rec)
                    added.add(rec)
                    lastSys = sid
                }
                if (added.isNotEmpty()) storage.saveGames(curList)
            }

            if (added.isEmpty()) {
                showToast("Nenhuma ROM .gb/.gbc válida encontrada")
                return@launch
            }
            games = curList
            sysFilter = lastSys
            selectedGameId = added.first().id
            hubMode = true
            pausedMenu = false
            showToast(if (added.size == 1) "Adicionado: ${added[0].title}" else "${added.size} jogos adicionados")

            for (r in added) {
                val res = MetadataScraper.scrape(r, storage, false)
                val updated = games.map { if (it.id == res.id) res else it }
                games = updated
                storage.saveGames(updated)
            }
        }
    }

    private fun saveProfilePhoto(uri: Uri) {
        scope.launch(Dispatchers.IO) {
            try {
                val raw = contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it) } ?: return@launch
                val sq = minOf(raw.width, raw.height)
                val crop = Bitmap.createBitmap(raw, (raw.width - sq) / 2, (raw.height - sq) / 2, sq, sq)
                val scaled = Bitmap.createScaledBitmap(crop, 160, 160, true)
                val outFile = File(storage.coverDir, "avatar_profile.png")
                FileOutputStream(outFile).use { scaled.compress(Bitmap.CompressFormat.PNG, 90, it) }
                raw.recycle(); crop.recycle(); scaled.recycle()
                withContext(Dispatchers.Main) {
                    val np = profile.copy(photoPath = outFile.absolutePath)
                    profile = np
                    storage.saveProfile(np)
                }
            } catch (_: Exception) {}
        }
    }

    private fun exportTrainerCardPng(totMs: Long, lv: Int, rank: String, favG: GameMeta?) {
        scope.launch(Dispatchers.IO) {
            try {
                val bmp = Bitmap.createBitmap(640, 360, Bitmap.Config.ARGB_8888)
                val c = AndroidCanvas(bmp)
                val p = Paint(Paint.ANTI_ALIAS_FLAG)
                c.drawColor(AndroidColor.parseColor("#19122B"))
                p.style = Paint.Style.STROKE; p.strokeWidth = 6f; p.color = AndroidColor.parseColor("#7A55C4")
                c.drawRect(8f, 8f, 632f, 352f, p)
                p.style = Paint.Style.FILL; p.color = AndroidColor.parseColor("#2B1D4D")
                c.drawRect(22f, 22f, 618f, 68f, p)
                p.color = AndroidColor.parseColor("#FFD23F"); p.textSize = 20f; p.isFakeBoldText = true
                c.drawText("AMETHYST • TRAINER CARD", 36f, 52f, p)
                p.color = AndroidColor.parseColor("#4FF08A")
                c.drawText("LV.$lv  ${profile.id}", 455f, 52f, p)
                p.color = AndroidColor.WHITE; p.textSize = 28f
                c.drawText(profile.name, 36f, 115f, p)
                p.color = AndroidColor.parseColor("#A283EE"); p.textSize = 16f
                c.drawText("RANK: $rank  |  ROMS: ${games.size}", 36f, 144f, p)
                p.color = AndroidColor.parseColor("#120D1F")
                c.drawRect(36f, 166f, 604f, 252f, p)
                p.color = AndroidColor.parseColor("#FFD23F"); p.textSize = 13f
                c.drawText("JOGO FAVORITO (POR TEMPO)", 52f, 190f, p)
                p.color = AndroidColor.WHITE; p.textSize = 22f
                c.drawText(favG?.title ?: "Nenhum jogo ainda", 52f, 220f, p)
                p.color = AndroidColor.parseColor("#CFC4F0"); p.textSize = 14f
                c.drawText(if (favG != null) "${if (favG.sys == "gbc") "Game Boy Color" else "Game Boy"} • ${formatPlaytime(favG.playedMs)}" else "", 52f, 242f, p)
                p.textSize = 15f
                c.drawText("TEMPO TOTAL: ${formatPlaytime(totMs)}", 36f, 296f, p)

                val fileName = "Amethyst-Card-${System.currentTimeMillis()}.png"
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    val cv = ContentValues().apply {
                        put(MediaStore.Images.Media.DISPLAY_NAME, fileName)
                        put(MediaStore.Images.Media.MIME_TYPE, "image/png")
                        put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/Amethyst")
                    }
                    val uri = contentResolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, cv)
                    if (uri != null) contentResolver.openOutputStream(uri)?.use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
                } else {
                    val f = File(filesDir, fileName)
                    FileOutputStream(f).use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
                }
                bmp.recycle()
                withContext(Dispatchers.Main) { showToast("Card salvo em Pictures/Amethyst") }
            } catch (_: Exception) {
                withContext(Dispatchers.Main) { showToast("Falha ao exportar Card") }
            }
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (inGame && !pausedMenu && !editMode) {
            val down = event.action == KeyEvent.ACTION_DOWN
            val up = event.action == KeyEvent.ACTION_UP
            if (down || up) {
                var handled = true
                when (event.keyCode) {
                    KeyEvent.KEYCODE_DPAD_RIGHT -> gpDirs = setBit(gpDirs, 0, down)
                    KeyEvent.KEYCODE_DPAD_LEFT -> gpDirs = setBit(gpDirs, 1, down)
                    KeyEvent.KEYCODE_DPAD_UP -> gpDirs = setBit(gpDirs, 2, down)
                    KeyEvent.KEYCODE_DPAD_DOWN -> gpDirs = setBit(gpDirs, 3, down)
                    KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_Z -> gpBtns = setBit(gpBtns, 0, down)
                    KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_X -> gpBtns = setBit(gpBtns, 1, down)
                    KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_SHIFT_LEFT -> gpBtns = setBit(gpBtns, 2, down)
                    KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_ENTER -> gpBtns = setBit(gpBtns, 3, down)
                    KeyEvent.KEYCODE_BUTTON_R1 -> if (down && event.repeatCount == 0) fastForward = !fastForward
                    else -> handled = false
                }
                if (handled) {
                    pushInput()
                    return true
                }
            }
        }
        return super.dispatchKeyEvent(event)
    }

    override fun dispatchGenericMotionEvent(ev: MotionEvent): Boolean {
        if (inGame && !pausedMenu && (ev.source and InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK &&
            ev.action == MotionEvent.ACTION_MOVE) {
            val ax = ev.getAxisValue(MotionEvent.AXIS_X)
            val ay = ev.getAxisValue(MotionEvent.AXIS_Y)
            val hx = ev.getAxisValue(MotionEvent.AXIS_HAT_X)
            val hy = ev.getAxisValue(MotionEvent.AXIS_HAT_Y)
            var m = 0
            if (ax > 0.45f || hx > 0.45f) m = m or 1
            if (ax < -0.45f || hx < -0.45f) m = m or 2
            if (ay < -0.45f || hy < -0.45f) m = m or 4
            if (ay > 0.45f || hy > 0.45f) m = m or 8
            gpDirs = m
            pushInput()
            return true
        }
        return super.dispatchGenericMotionEvent(ev)
    }

    private fun setBit(mask: Int, bit: Int, on: Boolean): Int =
        if (on) (mask or (1 shl bit)) else (mask and (1 shl bit).inv())

    private fun showToast(m: String) {
        toastText = m
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) applyFullscreen()
    }

    override fun onPause() {
        if (inGame && !pausedMenu) pauseGame()
        glView?.onPause()
        super.onPause()
    }

    override fun onResume() {
        super.onResume()
        glView?.onResume()
        applyFullscreen()
    }

    override fun onDestroy() {
        NativeCore.stopAudio()
        super.onDestroy()
    }

    private fun applyFullscreen() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(false)
            window.insetsController?.apply {
                hide(WindowInsets.Type.statusBars() or WindowInsets.Type.navigationBars())
                systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
            }
        } else {
            @Suppress("DEPRECATION")
            window.decorView.systemUiVisibility = (
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    or View.SYSTEM_UI_FLAG_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    or View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            )
        }
    }
}
