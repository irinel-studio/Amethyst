package com.irinelstudio.amethyst

import android.annotation.SuppressLint
import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas as AndroidCanvas
import android.graphics.Color as AndroidColor
import android.graphics.Paint
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.net.Uri
import android.opengl.GLSurfaceView
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.os.PowerManager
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
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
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
import java.nio.ByteBuffer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.zip.ZipInputStream
import kotlin.math.roundToInt

private const val TOAST_MS = 2800

class MainActivity : ComponentActivity() {

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private lateinit var storage: AmethystStorage
    private var glView: GLSurfaceView? = null

    private var games by mutableStateOf<List<GameMeta>>(emptyList())
    private var settings by mutableStateOf(AppSettings())
    private var profile by mutableStateOf(ProfileData())

    private var hubMode by mutableStateOf(true)
    private var sysFilter by mutableStateOf("*")
    private var settingsSys by mutableStateOf("gbc")
    private var gridView by mutableStateOf(false)
    private var selectedGameId by mutableStateOf<String?>(null)

    private var inGame by mutableStateOf(false)
    private var running by mutableStateOf(false)
    private var pausedMenu by mutableStateOf(false)
    private var profileOpen by mutableStateOf(false)
    private var editMode by mutableStateOf(false)
    private var fastForward by mutableStateOf(false)
    private var slowMotion by mutableStateOf(false)
    private var recorder: GameRecorder? = null
    private var recording by mutableStateOf(false)
    private var recordingsOpen by mutableStateOf(false)
    private var recElapsedText by mutableStateOf("00:00")
    private var activeSlot by mutableIntStateOf(0)
    private var gamepadActive by mutableStateOf(false)
    private var mappingKeyTarget by mutableStateOf<String?>(null)
    private var cartInfo by mutableStateOf(IntArray(5))
    private var fpsText by mutableIntStateOf(60)
    private var toastText by mutableStateOf("")
    private var toastVisible by mutableStateOf(false)
    private var toastSeq by mutableIntStateOf(0)
    private var clockBatText by mutableStateOf("")

    private var activeGame: GameMeta? = null
    private var linkActive by mutableStateOf(false)
    private var linkGame by mutableStateOf<GameMeta?>(null)
    private var activePlayer by mutableIntStateOf(0)
    private var pipBitmap by mutableStateOf<ImageBitmap?>(null)
    private val pipScratchBmp by lazy { Bitmap.createBitmap(160, 144, Bitmap.Config.ARGB_8888) }
    private var showSplash by mutableStateOf(true)
    private var sessionStartMs = 0L
    private var sessionAccumMs = 0L

    private var audioManager: AudioManager? = null
    private var focusRequest: Any? = null
    private val focusListener = AudioManager.OnAudioFocusChangeListener { change ->
        if (settings.audioFocus && inGame) {
            if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
                NativeCore.setAudioPaused(true)
            } else if (change == AudioManager.AUDIOFOCUS_GAIN && running) {
                NativeCore.setAudioPaused(false)
            }
        }
    }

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

    private val exportSavLauncher = registerForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        val g = activeGame ?: return@registerForActivityResult
        if (uri != null) {
            persistSram(true)
            val data = storage.loadSram(g.sramKey)
            if (data != null) {
                contentResolver.openOutputStream(uri)?.use { it.write(data) }
                showToast("Save (.sav) exportado")
            } else {
                showToast("Este jogo não possui SRAM")
            }
        }
    }

    private val importSavLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        val g = activeGame ?: return@registerForActivityResult
        if (uri != null) {
            val bytes = contentResolver.openInputStream(uri)?.use { it.readBytes() }
            if (bytes != null && bytes.isNotEmpty()) {
                storage.saveSram(g.sramKey, bytes)
                NativeCore.setSram(bytes)
                showToast("Save (.sav) importado")
            } else {
                showToast("Arquivo .sav inválido")
            }
        }
    }

    private val pickGbaBios = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            val bytes = contentResolver.openInputStream(uri)?.use { it.readBytes() }
            if (bytes != null && bytes.size == 16384) {
                java.io.File(filesDir, "gba_bios.bin").writeBytes(bytes)
                NativeCore.loadGbaBios(bytes)
                showToast("BIOS GBA (16KB) ativada")
            } else {
                showToast("BIOS inválida (precisa ter exatamente 16KB)")
            }
        }
    }

    private val exportBackupLauncher = registerForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { uri ->
        if (uri != null) {
            contentResolver.openOutputStream(uri)?.use { storage.exportFullBackupZip(it) }
            showToast("Backup completo (.zip) exportado")
        }
    }

    private val importBackupLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) {
            val ok = contentResolver.openInputStream(uri)?.use { storage.importFullBackupZip(it) } ?: false
            if (ok) {
                settings = storage.loadSettings(settingsSys)
                profile = storage.loadProfile()
                games = storage.loadGames()
                separateSharedSaves()
                applyPalette(settings)
                showToast("Backup completo restaurado")
            } else {
                showToast("Arquivo .zip de backup inválido")
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        storage = AmethystStorage(this)
        audioManager = getSystemService(Context.AUDIO_SERVICE) as AudioManager
        games = storage.loadGames()
        separateSharedSaves()
        // Abre já no perfil do console selecionado (antes abria com as opções gerais e salvava no GBC).
        settings = storage.loadSettings(settingsSys)
        AmyTheme.id = settings.themeId
        profile = storage.loadProfile()
        applyPalette(settings)
        AppLog.info("Amethyst iniciado (${games.size} ROMs)")
        // Jogos importados antes da correção podem ter a descrição de um personagem: busca de novo só esses.
        games.filter { MetadataScraper.looksLikeCharacter(it.desc) }.takeIf { it.isNotEmpty() }?.let { bad ->
            scope.launch {
                for (g in bad) {
                    val res = MetadataScraper.scrape(g, storage, false)
                    val updated = games.map { if (it.id == res.id) res else it }
                    games = updated
                    storage.saveGames(updated)
                }
            }
        }
        val prevHandler = Thread.getDefaultUncaughtExceptionHandler()
        Thread.setDefaultUncaughtExceptionHandler { t, e ->
            AppLog.error("Crash [${t.name}]: ${e.message ?: e.javaClass.simpleName}")
            prevHandler?.uncaughtException(t, e)
        }

        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                when {
                    editMode -> editMode = false
                    recordingsOpen -> recordingsOpen = false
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
            androidx.compose.runtime.SideEffect { AmyTheme.id = settings.themeId }
            LaunchedEffect(toastSeq) {
                if (toastVisible) {
                    delay(TOAST_MS.toLong())
                    toastVisible = false
                }
            }

            LaunchedEffect(inGame, running) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
                    val pm = getSystemService(Context.POWER_SERVICE) as? PowerManager
                    if (pm?.isSustainedPerformanceModeSupported == true) {
                        try {
                            window.setSustainedPerformanceMode(inGame && running)
                        } catch (_: Exception) {}
                    }
                }
            }

            LaunchedEffect(settings.showClockBat, inGame) {
                while (settings.showClockBat && inGame) {
                    val bm = getSystemService(Context.BATTERY_SERVICE) as BatteryManager
                    val pct = bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)
                    val tm = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())
                    clockBatText = "$tm • ${pct}%"
                    delay(15000)
                }
            }

            Box(modifier = Modifier.fillMaxSize().background(Color(0xFF07050D).t())) {
                // Game View (always kept when inGame or editMode)
                if (inGame || editMode) {
                    BoxWithConstraints(modifier = Modifier.fillMaxSize().background(Color(0xFF090710).t())) {
                        val density = LocalDensity.current
                        val wPx = with(density) { maxWidth.toPx() }
                        val hPx = with(density) { maxHeight.toPx() }
                        val isLandscape = wPx > hPx
                        val activeLay = settings.layoutFor(isLandscape)
                        val scrLay = if (editMode) editDraft["c"] ?: LayoutItem() else activeLay["c"] ?: LayoutItem()

                        if (!isLandscape) {
                            // Portrait Handheld Deck (bottom half)
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .fillMaxHeight(0.46f)
                                    .align(Alignment.BottomCenter)
                                    .background(Color(0xFF120E1D).t())
                            ) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .height(1.dp)
                                        .align(Alignment.TopCenter)
                                        .background(Color(0xFF2B2340).t())
                                )
                            }
                        }

                        val bezelMod = if (settings.bezel) {
                            Modifier
                                .background(Color(0xFF1C152B).t(), RoundedCornerShape(12.dp))
                                .border(2.dp, Color(0xFF5D4894).t(), RoundedCornerShape(12.dp))
                                .padding(7.dp)
                        } else Modifier

                        // Upper LCD Zone in Portrait, Full Area in Landscape
                        BoxWithConstraints(
                            modifier = if (isLandscape) {
                                Modifier.fillMaxSize()
                            } else {
                                Modifier
                                    .fillMaxWidth()
                                    .fillMaxHeight(0.54f)
                                    .align(Alignment.TopCenter)
                                    .padding(top = 62.dp, start = 12.dp, end = 12.dp, bottom = 10.dp)
                            },
                            contentAlignment = Alignment.Center
                        ) {
                            val zoneW = with(density) { maxWidth.toPx() }
                            val zoneH = with(density) { maxHeight.toPx() }
                            val screenAspect = if (activeGame?.sys == "gba") 240f / 160f else 160f / 144f
                            val screenMod = if (settings.fit == 1 && !settings.bezel) {
                                Modifier.fillMaxSize()
                            } else if (settings.fit == 2) {
                                val nw = if (activeGame?.sys == "gba") 240 else 160
                                val nh = if (activeGame?.sys == "gba") 160 else 144
                                val mult = minOf((zoneW / nw).toInt(), (zoneH / nh).toInt()).coerceAtLeast(1)
                                with(density) { Modifier.size((nw * mult).toDp(), (nh * mult).toDp()) }
                            } else {
                                val boxAspect = if (zoneH > 0f) zoneW / zoneH else screenAspect
                                if (boxAspect > screenAspect) {
                                    Modifier.fillMaxHeight(if (isLandscape) 0.95f else 1f).aspectRatio(screenAspect)
                                } else {
                                    Modifier.fillMaxWidth().aspectRatio(screenAspect)
                                }
                            }

                            Box(
                                modifier = screenMod
                                    .offset {
                                        IntOffset(
                                            (scrLay.x / 100f * wPx).roundToInt(),
                                            (scrLay.y / 100f * hPx).roundToInt()
                                        )
                                    }
                                    .graphicsLayer { scaleX = scrLay.s; scaleY = scrLay.s }
                                    .then(bezelMod)
                            ) {
                                GameGlSurface(
                                    modifier = Modifier.fillMaxSize(),
                                    getSettings = { settings },
                                    getRunning = { running },
                                    getFastForward = { fastForward },
                                    getSlowMotion = { slowMotion },
                                    onFpsUpdate = { fpsText = it },
                                    onAutoSaveSram = { autoSaveSramAsync() },
                                    onPipTick = {
                                        if (linkActive && settings.linkPip) {
                                            NativeCore.captureRgbaPip()?.let { rgba ->
                                                pipScratchBmp.copyPixelsFromBuffer(ByteBuffer.wrap(rgba))
                                                pipBitmap = pipScratchBmp.asImageBitmap()
                                            }
                                        }
                                    },
                                    onViewReady = { glView = it }
                                )
                            }
                        }

                        // Top-Left HUD Badges (FPS, Speed, Clock/Battery)
                        Row(
                            modifier = Modifier.align(Alignment.TopStart).padding(14.dp),
                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            if (settings.sfps && inGame) {
                                Text(
                                    "$fpsText FPS",
                                    color = Color(0xFF4FF08A),
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 11.sp,
                                    modifier = Modifier
                                        .background(Color(0xB80C0818).t(), RoundedCornerShape(999.dp))
                                        .padding(horizontal = 10.dp, vertical = 4.dp)
                                )
                            }
                            if (recording && inGame) {
                                Text(
                                    "● REC $recElapsedText",
                                    color = Color(0xFFFF4D5E),
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.ExtraBold,
                                    fontSize = 11.sp,
                                    modifier = Modifier
                                        .background(Color(0xB80C0818).t(), RoundedCornerShape(999.dp))
                                        .padding(horizontal = 10.dp, vertical = 4.dp)
                                )
                            }
                            if (settings.showFfBadge && inGame && (fastForward || slowMotion)) {
                                val spdTxt = if (fastForward) "${listOf(2, 3, 4, 6, 8, 10).getOrElse(settings.spd) { 4 }}x" else "0.5x"
                                Text(
                                    spdTxt,
                                    color = Color(0xFFFFD23F),
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.ExtraBold,
                                    fontSize = 11.sp,
                                    modifier = Modifier
                                        .background(Color(0xB8251A44).t(), RoundedCornerShape(999.dp))
                                        .padding(horizontal = 10.dp, vertical = 4.dp)
                                )
                            }
                            if (settings.showClockBat && inGame && clockBatText.isNotEmpty()) {
                                Text(
                                    clockBatText,
                                    color = Color(0xFFD5BEFF).t(),
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 11.sp,
                                    modifier = Modifier
                                        .background(Color(0xB80C0818).t(), RoundedCornerShape(999.dp))
                                        .padding(horizontal = 10.dp, vertical = 4.dp)
                                )
                            }
                        }

                        ControlsAndEditorOverlay(
                            settings = settings,
                            isLandscape = isLandscape,
                            gamepadActive = gamepadActive,
                            editMode = editMode,
                            fastForward = fastForward,
                            recording = recording,
                            linkActive = linkActive,
                            activePlayer = activePlayer,
                            pipBitmap = pipBitmap,
                            onSwitchPlayer = { switchLinkPlayer() },
                            onDirChange = { mask ->
                                gamepadActive = false
                                val prev = touchDirs
                                touchDirs = mask
                                if ((mask and prev.inv()) != 0) vibrateTap()
                                pushInput()
                            },
                            onBtnChange = { bit, down ->
                                gamepadActive = false
                                val prev = touchBtns
                                touchBtns = if (down) (touchBtns or (1 shl bit)) else (touchBtns and (1 shl bit).inv())
                                if (down && ((prev ushr bit) and 1) == 0) vibrateTap()
                                pushInput()
                            },
                            onSetFastForward = { fastForward = it },
                            onToggleRecording = { toggleRecording() },
                            onRewind = { triggerRewind() },
                            onQuickSave = { saveSlot(activeSlot, resumeAfter = false) },
                            onQuickLoad = { loadSlot(activeSlot, resumeAfter = false) },
                            onOpenMenu = { pauseGame() },
                            isGba = activeGame?.sys == "gba",
                            onSaveLayout = { newLay ->
                                updateSettings(settings.withLayout(isLandscape, newLay))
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
                AnimatedVisibility(
                    visible = !inGame && !editMode,
                    enter = fadeIn(tween(260)),
                    exit = fadeOut(tween(160))
                ) {
                    AmethystHomeScreen(
                        games = games,
                        profile = profile,
                        settings = settings,
                        storage = storage,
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
                        onOpenSettings = {
                            if (sysFilter == "gb" || sysFilter == "gbc" || sysFilter == "gba") {
                                settingsSys = sysFilter
                                settings = storage.loadSettings(sysFilter)
                            }
                            pausedMenu = true
                        },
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
                                val romBytes = withContext(Dispatchers.IO) { storage.loadRomBytes(g.id) }
                                val fixedGame = if (romBytes != null) {
                                    val orig = RomHeader.origTitle(romBytes, g.title)
                                    if (orig.isNotEmpty()) g.copy(title = orig) else g
                                } else g
                                val res = MetadataScraper.scrape(fixedGame, storage, true)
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

                AnimatedVisibility(
                    visible = pausedMenu && !editMode,
                    enter = fadeIn(tween(200)) + scaleIn(tween(260, easing = FastOutSlowInEasing), initialScale = 0.96f),
                    exit = fadeOut(tween(150)) + scaleOut(tween(150), targetScale = 0.97f)
                ) {
                    val curElapsed = sessionAccumMs + (if (sessionStartMs > 0L) (System.currentTimeMillis() - sessionStartMs) else 0L)
                    val sec = (curElapsed / 1000L).toInt()
                    val sessTxt = String.format(Locale.getDefault(), "%02d:%02d", sec / 60, sec % 60)
                    SettingsModal(
                        inGame = inGame,
                        fastForward = fastForward,
                        slowMotion = slowMotion,
                        recording = recording,
                        activeGame = activeGame,
                        games = games,
                        linkActive = linkActive,
                        linkGame = linkGame,
                        activePlayer = activePlayer,
                        sessionDurationText = sessTxt,
                        fpsText = fpsText,
                        cartInfo = cartInfo,
                        settings = settings,
                        settingsSys = settingsSys,
                        onSelectSettingsSys = { sys ->
                            settingsSys = sys
                            settings = storage.loadSettings(sys)
                        },
                        storage = storage,
                        activeSlot = activeSlot,
                        onSelectSlot = { activeSlot = it },
                        onUpdateSettings = { ns -> updateSettings(ns) },
                        onUpdateGameMeta = { ng ->
                            activeGame = ng
                            NativeCore.setCheats(ng.cheats.toTypedArray())
                            val updated = games.map { if (it.id == ng.id) ng else it }
                            games = updated
                            storage.saveGames(updated)
                        },
                        onClose = { resumeFromMenu() },
                        onSaveState = { slot -> saveSlot(slot, resumeAfter = false) },
                        onLoadState = { slot -> loadSlot(slot, resumeAfter = true) },
                        onRewindStep = {
                            if (triggerRewind()) resumeFromMenu()
                        },
                        onScreenshot = { exportGameScreenshot() },
                        onExportSav = {
                            val name = (activeGame?.title ?: "save").replace(Regex("[^a-zA-Z0-9._-]"), "_") + ".sav"
                            exportSavLauncher.launch(name)
                        },
                        onImportSav = { importSavLauncher.launch(arrayOf("*/*")) },
                        onExportBackup = {
                            val stamp = java.text.SimpleDateFormat("yyyyMMdd-HHmm", java.util.Locale.US).format(java.util.Date())
                            exportBackupLauncher.launch("Amethyst-Saves-$stamp.zip")
                        },
                        onImportBackup = { importBackupLauncher.launch(arrayOf("application/zip", "*/*")) },
                        onToggleFastForward = { fastForward = !fastForward },
                        onToggleRecording = { toggleRecording() },
                        onOpenRecordings = { recordingsOpen = true },
                        onToggleSlowMotion = { slowMotion = !slowMotion },
                        onStartLink = { g2 -> startLinkSession(g2) },
                        onStopLink = { stopLinkSession() },
                        onSwitchPlayer = { switchLinkPlayer() },
                        onResetP2 = {
                            if (linkActive) {
                                NativeCore.reset2()
                                linkGame?.let { g2 ->
                                    val s2 = if (settings.linkP2SeparateSav) storage.loadSram2(g2.sramKey) else storage.loadSram(g2.sramKey)
                                    s2?.let { NativeCore.setSram2(it) }
                                }
                                showToast("Jogador 2 reiniciado")
                            }
                        },
                        onResetGame = {
                            persistSram(true)
                            NativeCore.reset()
                            activeGame?.let { g ->
                                storage.loadSram(g.sramKey)?.let { NativeCore.setSram(it) }
                                storage.loadRtc(g.sramKey)?.let { NativeCore.setRtcData(it) }
                                NativeCore.setCheats(g.cheats.toTypedArray())
                            }
                            NativeCore.rewindClear()
                            resumeFromMenu()
                        },
                        onExitToHome = { exitToHome() },
                        onEditLayout = {
                            pausedMenu = false
                            val isLand = resources.configuration.orientation == android.content.res.Configuration.ORIENTATION_LANDSCAPE
                            editDraft.clear()
                            editDraft.putAll(settings.layoutFor(isLand))
                            selectedEd = "dp"
                            editMode = true
                        },
                        onPickFolder = { pickFolder.launch(null) },
                        onPickFiles = { pickFiles.launch(arrayOf("*/*")) },
                        hasGbaBios = java.io.File(filesDir, "gba_bios.bin").let { it.exists() && it.length() == 16384L },
                        onPickGbaBios = { pickGbaBios.launch(arrayOf("*/*")) },
                        onClearGbaBios = {
                            java.io.File(filesDir, "gba_bios.bin").delete()
                            NativeCore.loadGbaBios(null)
                            showToast("Usando HLE original do Amethyst")
                        },
                        onClearStates = {
                            storage.clearAllStates()
                            showToast("Estados salvos limpos")
                        },
                        onResetDefaults = {
                            // Volta só as opções deste console; tema e biblioteca (valem para o app todo) ficam.
                            updateSettings(AppSettings().copy(
                                themeId = settings.themeId,
                                gridColumns = settings.gridColumns,
                                quickResumeHub = settings.quickResumeHub,
                                confirmReset = settings.confirmReset
                            ))
                            showToast("Padrões restaurados")
                        },
                        mappingKeyTarget = mappingKeyTarget,
                        onStartMappingKey = { mappingKeyTarget = it }
                    )
                }

                AnimatedVisibility(
                    visible = profileOpen,
                    enter = fadeIn(tween(200)) + scaleIn(tween(280, easing = FastOutSlowInEasing), initialScale = 0.95f),
                    exit = fadeOut(tween(150)) + scaleOut(tween(150), targetScale = 0.97f)
                ) {
                    ProfileModal(
                        profile = profile,
                        games = games,
                        storage = storage,
                        onUpdateProfile = { np ->
                            profile = np
                            storage.saveProfile(np)
                        },
                        onPickPhoto = { pickProfilePhoto.launch("image/*") },
                        onExportPng = { totMs, lv, rank, favG ->
                            exportPlayerCardPng(totMs, lv, rank, favG)
                        },
                        onExportBackup = {
                            val stamp = java.text.SimpleDateFormat("yyyyMMdd-HHmm", java.util.Locale.US).format(java.util.Date())
                            exportBackupLauncher.launch("Amethyst-Saves-$stamp.zip")
                        },
                        onImportBackup = { importBackupLauncher.launch(arrayOf("application/zip", "*/*")) },
                        onToast = { msg -> showToast(msg) },
                        onOpenRecordings = { recordingsOpen = true },
                        onClose = { profileOpen = false }
                    )
                }

                AnimatedVisibility(
                    visible = recordingsOpen,
                    enter = fadeIn(tween(200)) + scaleIn(tween(240, easing = FastOutSlowInEasing), initialScale = 0.96f),
                    exit = fadeOut(tween(150)) + scaleOut(tween(150), targetScale = 0.98f)
                ) {
                    RecordingsModal(
                        onToast = { msg -> showToast(msg) },
                        onClose = { recordingsOpen = false }
                    )
                }

                AmyToast(
                    message = toastText,
                    visible = toastVisible,
                    seq = toastSeq,
                    durationMs = TOAST_MS,
                    modifier = Modifier
                        .align(Alignment.TopCenter)
                        .padding(top = 14.dp)
                )

                // Animated Entry Splash: a gema "glitch" entra tremendo, assenta no logo final,
                // o nome é digitado com separação de cor e a tela sai com fade + leve zoom.
                AnimatedVisibility(
                    visible = showSplash,
                    exit = fadeOut(tween(380)) + scaleOut(targetScale = 1.08f, animationSpec = tween(380))
                ) {
                    val progress = remember { Animatable(0f) }
                    LaunchedEffect(Unit) {
                        progress.animateTo(1f, tween(1700, easing = androidx.compose.animation.core.LinearEasing))
                        showSplash = false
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
                            .clickable { showSplash = false },
                        contentAlignment = Alignment.Center
                    ) {
                        Column(
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(14.dp)
                        ) {
                            Box(contentAlignment = Alignment.Center, modifier = Modifier.size(150.dp)) {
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
                                        .size(96.dp)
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
                                    Text(shown, color = Color(0xB3FF4FD8), fontSize = 26.sp, fontWeight = FontWeight.ExtraBold,
                                        fontFamily = FontFamily.Monospace, letterSpacing = 5.sp,
                                        modifier = Modifier.graphicsLayer { translationX = -titleSplit * density })
                                    Text(shown, color = Color(0xB338E1FF), fontSize = 26.sp, fontWeight = FontWeight.ExtraBold,
                                        fontFamily = FontFamily.Monospace, letterSpacing = 5.sp,
                                        modifier = Modifier.graphicsLayer { translationX = titleSplit * density })
                                }
                                Text(shown, color = Color(0xFFE6D6FF).t(), fontSize = 26.sp, fontWeight = FontWeight.ExtraBold,
                                    fontFamily = FontFamily.Monospace, letterSpacing = 5.sp)
                            }
                            Text(
                                "GAME BOY · COLOR · ADVANCE",
                                color = Color(0xFF8E7FB5).t(),
                                fontSize = 10.sp,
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
        }

        applyFullscreen()
    }

    private fun pushInput() {
        val d = touchDirs or gpDirs
        val b = touchBtns or gpBtns
        // Botões: bits 0..3 = A, B, Select, Start; bits 4..5 = R, L (só GBA).
        // A máscara precisa incluir os bits 4 e 5; com "and 15" o L e o R ficavam sempre apertados no GBA.
        NativeCore.setInput(d.inv() and 15, b.inv() and 0x3F)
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

    private fun applyPalette(s: AppSettings) {
        NativeCore.setAudioFilter(s.audioFilter)
        if (s.pal == 4 && s.customPal.size >= 4) {
            NativeCore.setCustomDmgPalette(
                s.customPal[0].toInt(),
                s.customPal[1].toInt(),
                s.customPal[2].toInt(),
                s.customPal[3].toInt()
            )
        } else {
            NativeCore.setDmgPalette(s.pal)
        }
    }

    private fun requestFocusIfNeeded() {
        if (!settings.audioFocus) return
        val am = audioManager ?: return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val req = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build()
                )
                .setOnAudioFocusChangeListener(focusListener)
                .build()
            focusRequest = req
            am.requestAudioFocus(req)
        } else {
            @Suppress("DEPRECATION")
            am.requestAudioFocus(focusListener, AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN)
        }
    }

    private fun abandonFocus() {
        val am = audioManager ?: return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            (focusRequest as? AudioFocusRequest)?.let { am.abandonAudioFocusRequest(it) }
        } else {
            @Suppress("DEPRECATION")
            am.abandonAudioFocus(focusListener)
        }
    }

    private fun saveSlot(slot: Int, resumeAfter: Boolean) {
        val g = activeGame ?: return
        val key = g.sramKey
        val st = NativeCore.saveState() ?: return
        val thumb = NativeCore.captureRgba()
        val isGba = g.sys == "gba"
        storage.saveState(key, st, slot, thumb, if (isGba) 240 else 160, if (isGba) 160 else 144)
        showToast("Slot ${slot + 1} salvo")
        if (resumeAfter) resumeFromMenu()
    }

    private fun loadSlot(slot: Int, resumeAfter: Boolean) {
        val key = activeGame?.sramKey ?: return
        val st = storage.loadState(key, slot)
        if (st != null && NativeCore.loadState(st)) {
            showToast("Slot ${slot + 1} carregado")
            if (resumeAfter) resumeFromMenu()
        } else {
            showToast("Slot ${slot + 1} vazio")
        }
    }

    private fun triggerRewind(): Boolean {
        if (!settings.rewindOn) return false
        if (NativeCore.rewindStep()) {
            showToast("⏪ Voltou no tempo")
            return true
        }
        showToast("Sem histórico de rewind")
        return false
    }

    private fun updateSettings(ns: AppSettings) {
        val audioChanged = ns.lat != settings.lat
        settings = ns
        storage.saveSettings(ns, settingsSys)
        applyPalette(ns)
        if (inGame && audioChanged) {
            NativeCore.startAudio(ns.lat)
        }
    }

    // ---------- Gravador de vídeo interno ----------

    private fun toggleRecording() {
        if (recording) stopRecording() else startRecording()
    }

    private fun startRecording() {
        if (!inGame || recorder != null) return
        val g = activeGame ?: return
        var self: GameRecorder? = null
        val r = GameRecorder(
            context = this,
            isGba = g.sys == "gba",
            overlay = settings.recInputOverlay,
            gameName = g.title
        ) { _, msg ->
            // Se parou sozinha (erro), devolve o botão ao estado normal.
            if (recorder != null && recorder === self) {
                recorder = null
                recording = false
            }
            showToast(msg)
        }
        self = r
        val err = r.start()
        if (err != null) {
            showToast(err)
            return
        }
        recorder = r
        recording = true
        recElapsedText = "00:00"
        showToast("Gravando vídeo")
        scope.launch {
            while (recorder === r) {
                val sec = (r.elapsedMs / 1000L).toInt()
                recElapsedText = String.format(Locale.getDefault(), "%02d:%02d", sec / 60, sec % 60)
                delay(500)
            }
        }
    }

    private fun stopRecording() {
        val r = recorder ?: return
        recorder = null
        recording = false
        r.stop()
        showToast("Salvando vídeo…")
    }

    private fun launchGame(g: GameMeta) {
        stopRecording()
        val rom = storage.loadRomBytes(g.id)
        if (rom == null) {
            AppLog.error("ROM não encontrada: ${g.title}")
            showToast("ROM não encontrada. Adicione novamente.")
            return
        }
        settingsSys = g.sys
        val loadedSet = storage.loadSettings(g.sys)
        settings = loadedSet
        val forceModel = if (g.sys == "gba") 3 else loadedSet.sysm
        if (g.sys == "gba") {
            val biosFile = java.io.File(filesDir, "gba_bios.bin")
            if (biosFile.exists() && biosFile.length() == 16384L) {
                NativeCore.loadGbaBios(biosFile.readBytes())
            } else {
                NativeCore.loadGbaBios(null)
            }
        }
        if (g.sramKey.isEmpty()) {
            val fixedKey = "${g.sys}:${g.id}"
            val updatedGame = g.copy(sramKey = fixedKey)
            games = games.map { if (it.id == g.id) updatedGame else it }
            storage.saveGames(games)
            return launchGame(updatedGame)
        }
        NativeCore.loadRom(rom, forceModel)
        if (g.sys == "gba") {
            NativeCore.setGbaOptions(loadedSet.gbaSaveType, loadedSet.gbaRtcForce)
        }
        val loadedSav = storage.loadSram(g.sramKey)
        if (loadedSav != null) {
            NativeCore.setSram(loadedSav)
            AppLog.info("Save carregado: ${g.title} (${loadedSav.size}B, key=${g.sramKey})")
        } else {
            AppLog.info("Sem save prévio: ${g.title} (key=${g.sramKey})")
        }
        storage.loadRtc(g.sramKey)?.let { NativeCore.setRtcData(it) }
        NativeCore.setCheats(g.cheats.toTypedArray())
        applyPalette(loadedSet)
        if (loadedSet.autoState) {
            storage.loadState(g.sramKey, 99)?.let { NativeCore.loadState(it) }
        }
        NativeCore.rewindClear()
        cartInfo = NativeCore.getCartInfo()
        AppLog.info("Iniciado: ${g.title} (SYS=${g.sys.uppercase()}, MBC/SAV=${cartInfo.getOrNull(0)}, ${rom.size / 1024}KB)")
        NativeCore.startAudio(loadedSet.lat)
        NativeCore.setAudioPaused(false)
        requestFocusIfNeeded()
        activeGame = g
        sessionAccumMs = 0L
        sessionStartMs = System.currentTimeMillis()
        inGame = true
        running = true
        pausedMenu = false
        fastForward = false
        slowMotion = false
        touchDirs = 0
        touchBtns = 0
        pushInput()
    }

    private fun pauseGame() {
        if (!inGame) return
        running = false
        NativeCore.setAudioPaused(true)
        persistPlaySession(captureCover = true)
        persistSram(true)
        if (settings.autoState) {
            activeGame?.let { g ->
                NativeCore.saveState()?.let { storage.saveState(g.sramKey, it, 99) }
            }
        }
        pausedMenu = true
    }

    private fun resumeFromMenu() {
        pausedMenu = false
        mappingKeyTarget = null
        if (!inGame) return
        sessionStartMs = System.currentTimeMillis()
        requestFocusIfNeeded()
        NativeCore.setAudioPaused(false)
        running = true
    }

    private fun startLinkSession(g2: GameMeta) {
        val rom2 = storage.loadRomBytes(g2.id)
        if (rom2 == null) {
            showToast("ROM do Jogador 2 não encontrada")
            return
        }
        NativeCore.startLink(rom2, settings.sysm)
        val sram2 = if (settings.linkP2SeparateSav) storage.loadSram2(g2.sramKey) ?: storage.loadSram(g2.sramKey) else storage.loadSram(g2.sramKey)
        sram2?.let { NativeCore.setSram2(it) }
        val rtc2 = if (settings.linkP2SeparateSav) storage.loadRtc2(g2.sramKey) else storage.loadRtc(g2.sramKey)
        rtc2?.let { NativeCore.setRtc2Data(it) }
        applyPalette(settings)
        linkGame = g2
        linkActive = true
        activePlayer = 0
        NativeCore.setActiveLinkPlayer(0)
        showToast("Link Cable conectado: ${g2.title}")
        resumeFromMenu()
    }

    private fun stopLinkSession() {
        persistLinkP2(true)
        NativeCore.stopLink()
        linkActive = false
        linkGame = null
        activePlayer = 0
        pipBitmap = null
        showToast("Link Cable desconectado")
    }

    private fun switchLinkPlayer() {
        if (!linkActive) return
        activePlayer = if (activePlayer == 0) 1 else 0
        NativeCore.setActiveLinkPlayer(activePlayer)
        showToast("Controlando Jogador ${activePlayer + 1}")
    }

    private fun persistLinkP2(force: Boolean) {
        if (!linkActive) return
        val g2 = linkGame ?: return
        NativeCore.getRtc2Data()?.let {
            if (settings.linkP2SeparateSav) storage.saveRtc2(g2.sramKey, it) else storage.saveRtc(g2.sramKey, it)
        }
        val s2 = NativeCore.getSram2IfDirty(force) ?: return
        if (settings.linkP2SeparateSav) storage.saveSram2(g2.sramKey, s2) else storage.saveSram(g2.sramKey, s2)
    }

    private fun exitToHome() {
        stopRecording()
        running = false
        NativeCore.setAudioPaused(true)
        NativeCore.stopAudio()
        abandonFocus()
        persistPlaySession(captureCover = true)
        persistSram(true)
        if (linkActive) stopLinkSession()
        if (settings.autoState) {
            activeGame?.let { g ->
                NativeCore.saveState()?.let { storage.saveState(g.sramKey, it, 99) }
            }
        }
        NativeCore.rewindClear()
        pausedMenu = false
        inGame = false
        fastForward = false
        slowMotion = false
        activeGame = null
    }

    private val sramLock = Any()
    private val autoSaveExecutor = java.util.concurrent.Executors.newSingleThreadExecutor { r ->
        Thread(r, "amethyst-autosave").apply { priority = Thread.MIN_PRIORITY; isDaemon = true }
    }
    @Volatile private var autoSavePending = false
    private var autoSaveTicks = 0

    /**
     * Salvamento automático (a cada ~2 s): roda numa thread separada para a gravação no armazenamento
     * não travar o desenho da tela em celulares com memória lenta. O relógio (RTC) só é regravado
     * quando o save mudou ou a cada ~1 minuto.
     */
    private fun autoSaveSramAsync() {
        if (autoSavePending) return
        autoSavePending = true
        val withRtc = (++autoSaveTicks % 30) == 0
        autoSaveExecutor.execute {
            try { persistSram(false, withRtc) } catch (_: Exception) {} finally { autoSavePending = false }
        }
    }

    private fun persistSram(force: Boolean, withRtc: Boolean = true) = synchronized(sramLock) {
        val g = activeGame ?: return@synchronized
        if (linkActive) persistLinkP2(force)
        val sram = NativeCore.getSramIfDirty(force)
        if (withRtc || force || sram != null) NativeCore.getRtcData()?.let { storage.saveRtc(g.sramKey, it) }
        if (sram == null) return@synchronized
        storage.saveSram(g.sramKey, sram)
        if (force) AppLog.info("Save gravado: ${g.title} (${sram.size}B, key=${g.sramKey})")
    }

    private fun persistPlaySession(captureCover: Boolean) {
        val g = activeGame ?: return
        val delta = if (sessionStartMs > 0L) (System.currentTimeMillis() - sessionStartMs).coerceAtLeast(0L) else 0L
        sessionStartMs = 0L
        sessionAccumMs += delta
        var cov = g.coverPath
        if (captureCover && delta > 2000L && cov.isEmpty()) {
            NativeCore.captureRgba()?.let { rgba ->
                val isGba = g.sys == "gba"
                storage.saveScreenshotCover(g.id, rgba, if (isGba) 240 else 160, if (isGba) 160 else 144)?.let { cov = it }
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

    private fun exportGameScreenshot() {
        val rgba = NativeCore.captureRgba() ?: return
        val isGba = activeGame?.sys == "gba"
        val sw = if (isGba) 240 else 160
        val sh = if (isGba) 160 else 144
        scope.launch(Dispatchers.IO) {
            try {
                val raw = Bitmap.createBitmap(sw, sh, Bitmap.Config.ARGB_8888)
                raw.copyPixelsFromBuffer(ByteBuffer.wrap(rgba))
                val bmp = Bitmap.createScaledBitmap(raw, sw * 4, sh * 4, false)
                raw.recycle()
                val fileName = "Amethyst-Snap-${System.currentTimeMillis()}.png"
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    val cv = ContentValues().apply {
                        put(MediaStore.Images.Media.DISPLAY_NAME, fileName)
                        put(MediaStore.Images.Media.MIME_TYPE, "image/png")
                        put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/Amethyst")
                    }
                    val uri = contentResolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, cv)
                    if (uri != null) contentResolver.openOutputStream(uri)?.use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
                } else {
                    FileOutputStream(File(filesDir, fileName)).use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) }
                }
                bmp.recycle()
                withContext(Dispatchers.Main) { showToast("Captura salva em Pictures/Amethyst") }
            } catch (_: Exception) {
                withContext(Dispatchers.Main) { showToast("Erro ao salvar captura") }
            }
        }
    }

    private fun collectRomDocs(dir: DocumentFile, depth: Int, out: MutableList<DocumentFile>) {
        if (depth > 3) return
        for (child in dir.listFiles()) {
            if (child.isDirectory) collectRomDocs(child, depth + 1, out)
            else if (child.isFile) out.add(child)
        }
    }

    private fun importFolder(treeUri: Uri) {
        val doc = DocumentFile.fromTreeUri(this, treeUri) ?: return
        val files = mutableListOf<DocumentFile>()
        collectRomDocs(doc, 0, files)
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
                fun addRomEntry(fileName: String, bytes: ByteArray) {
                    if (bytes.size < 0x150) return
                    if (bytes[0] == 0x50.toByte() && bytes[1] == 0x4B.toByte()) return
                    val isGba = RomHeader.isGbaRom(bytes, fileName)
                    val isCgb = !isGba && (bytes[0x143].toInt() and 0x80) != 0
                    val sid = when {
                        isGba -> "gba"
                        isCgb -> "gbc"
                        else -> "gb"
                    }
                    val origTitle = RomHeader.origTitle(bytes, fileName)
                    val baseId = "$origTitle:${bytes.size}"
                    // Mesmo título e mesmo tamanho, mas conteúdo diferente (comum em hacks de Pokémon):
                    // é outro jogo, não uma reimportação. Ganha id próprio para não substituir a ROM do original.
                    val tag = storage.romTag(bytes)
                    val storedTag = if (curList.any { it.id == baseId }) storage.romTagForId(baseId) else null
                    val isDifferentRom = storedTag != null && storedTag != tag
                    val id = if (isDifferentRom) "$baseId:$tag" else baseId
                    val title = if (isDifferentRom) {
                        val fileTitle = fileName.substringBeforeLast('.').trim()
                        if (fileTitle.isNotEmpty() && !fileTitle.equals(origTitle, ignoreCase = true)) fileTitle else "$origTitle (2)"
                    } else origTitle
                    val baseSramKey = if (isGba) {
                        "gba:" + RomHeader.rawGbaHeader(bytes).ifEmpty { title }
                    } else {
                        "gb:" + RomHeader.rawHeader(bytes).ifEmpty { title }
                    }
                    storage.saveRomBytes(id, bytes)
                    val existing = curList.indexOfFirst { it.id == id }
                    // Hack com o mesmo título interno do jogo original não divide mais o save com ele.
                    val sramKey = if (existing >= 0) baseSramKey else storage.sramKeyFor(baseSramKey, bytes, curList, id)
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

                for (df in docs) {
                    val name = df.name ?: continue
                    val ext = name.substringAfterLast('.', "").lowercase()
                    if (ext == "zip") {
                        contentResolver.openInputStream(df.uri)?.use { rawIn ->
                            ZipInputStream(rawIn).use { zis ->
                                var entry = zis.nextEntry
                                while (entry != null) {
                                    val eName = entry.name.substringAfterLast('/')
                                    val eExt = eName.substringAfterLast('.', "").lowercase()
                                    if (!entry.isDirectory && (eExt == "gb" || eExt == "gbc" || eExt == "gba")) {
                                        addRomEntry(eName, zis.readBytes())
                                    }
                                    zis.closeEntry()
                                    entry = zis.nextEntry
                                }
                            }
                        }
                    } else if (ext == "gb" || ext == "gbc" || ext == "gba" || ext == "bin" || ext.isEmpty()) {
                        val bytes = contentResolver.openInputStream(df.uri)?.use { it.readBytes() } ?: continue
                        if (ext == "gb" || ext == "gbc" || ext == "gba" || RomHeader.isGbaRom(bytes, name)) {
                            addRomEntry(name, bytes)
                        }
                    }
                }
                if (added.isNotEmpty()) storage.saveGames(curList)
            }

            if (added.isEmpty()) {
                showToast("Nenhuma ROM .gb/.gbc/.gba válida encontrada")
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

    /** Jogos diferentes que dividiam o mesmo save (ex.: hack e original) passam a ter um save cada. */
    private fun separateSharedSaves() {
        try {
            val (updated, split) = storage.splitSharedSaveKeys(games)
            if (split.isNotEmpty()) {
                games = updated
                AppLog.info("Saves separados (cada um começa com uma cópia do save que era dividido): ${split.joinToString()}")
                showToast(if (split.size == 1) "Save separado: ${split[0]}" else "${split.size} jogos ganharam save próprio")
            }
        } catch (e: Exception) {
            AppLog.warn("Não foi possível separar saves divididos: ${e.message}")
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

    private fun exportPlayerCardPng(totMs: Long, lv: Int, rank: String, favG: GameMeta?) {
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
                c.drawText("AMETHYST • CARTÃO DO JOGADOR", 36f, 52f, p)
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

    // Sobrescrever dispatchKeyEvent é a única forma de interceptar as teclas do gamepad antes da Activity.
    // O lint marca como API restrita do androidx.core, mas esse uso é intencional.
    @SuppressLint("RestrictedApi")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val mapTarget = mappingKeyTarget
        if (pausedMenu && mapTarget != null && event.action == KeyEvent.ACTION_DOWN && event.keyCode != KeyEvent.KEYCODE_BACK) {
            val newMap = settings.keymap.toMutableMap()
            newMap[mapTarget] = event.keyCode
            updateSettings(settings.copy(keymap = newMap))
            mappingKeyTarget = null
            showToast("Botão mapeado (#${event.keyCode})")
            return true
        }
        if (inGame && !pausedMenu && !editMode) {
            val down = event.action == KeyEvent.ACTION_DOWN
            val up = event.action == KeyEvent.ACTION_UP
            if (down || up) {
                val km = settings.keymap
                val kc = event.keyCode
                var handled = true
                when (kc) {
                    km["a"], KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_Z -> gpBtns = setBit(gpBtns, 0, down)
                    km["b"], KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_X -> gpBtns = setBit(gpBtns, 1, down)
                    km["sel"], KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_SHIFT_LEFT -> gpBtns = setBit(gpBtns, 2, down)
                    km["start"], KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_ENTER -> gpBtns = setBit(gpBtns, 3, down)
                    km["ff"], KeyEvent.KEYCODE_BUTTON_R1 -> {
                        if (settings.ffHold) fastForward = down
                        else if (down && event.repeatCount == 0) fastForward = !fastForward
                    }
                    KeyEvent.KEYCODE_DPAD_RIGHT -> gpDirs = setBit(gpDirs, 0, down)
                    KeyEvent.KEYCODE_DPAD_LEFT -> gpDirs = setBit(gpDirs, 1, down)
                    KeyEvent.KEYCODE_DPAD_UP -> gpDirs = setBit(gpDirs, 2, down)
                    KeyEvent.KEYCODE_DPAD_DOWN -> gpDirs = setBit(gpDirs, 3, down)
                    else -> handled = false
                }
                if (handled) {
                    if (down) gamepadActive = true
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
            if (m != 0) gamepadActive = true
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
        toastVisible = true
        toastSeq++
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
        stopRecording()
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
