package com.irinelstudio.amethyst.desktop

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import com.irinelstudio.amethyst.AmethystSplash
import com.irinelstudio.amethyst.AmethystStorage
import com.irinelstudio.amethyst.GameMeta
import com.irinelstudio.amethyst.MetadataScraper
import com.irinelstudio.amethyst.RomHeader
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import kotlinx.coroutines.swing.Swing
import kotlinx.coroutines.withContext
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEvent
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.isAltPressed
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.type
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.WindowPlacement
import androidx.compose.ui.window.WindowPosition
import androidx.compose.ui.window.application
import androidx.compose.ui.window.rememberWindowState
import java.awt.FileDialog
import java.awt.Frame
import java.awt.event.WindowAdapter
import java.awt.event.WindowEvent
import java.io.File
import javax.swing.JFileChooser
import javax.swing.UIManager

/** Estado do app inteiro: tela atual, jogo aberto e mensagens rápidas. */
private const val NAMES_VERSION = 1

class AppState(val settings: DesktopSettings) {
    val emu = Emulator(settings)
    var screen by mutableStateOf(Screen.Home)
    var toast by mutableStateOf<Pair<String, Long>?>(null)
    var paused by mutableStateOf(false)
    var fullscreen by mutableStateOf(false)
    var settingsVersion by mutableStateOf(0)
    var stateSlot by mutableStateOf(0)
    /** Ação esperando uma tecla nova (tela de trocar teclas). */
    var capturing by mutableStateOf<String?>(null)

    /** Tecla -> (é direção, bit). Refeito quando o jogador troca uma tecla. */
    var keyBits: Map<Long, Pair<Boolean, Int>> = Bindings.toBits(settings.keys)
        private set

    fun assignKey(action: String, code: Long) {
        // Uma tecla só faz uma coisa: se ela já era de outra ação, as duas trocam de lugar.
        val old = settings.keys[action]
        settings.keys.entries.firstOrNull { it.key != action && it.value == code }?.let { other ->
            if (old != null) settings.keys[other.key] = old else settings.keys.remove(other.key)
        }
        settings.keys[action] = code
        keyBits = Bindings.toBits(settings.keys)
        changed()
    }

    fun resetKeys() {
        settings.keys.clear()
        settings.keys.putAll(Bindings.defaults())
        keyBits = Bindings.toBits(settings.keys)
        changed()
    }

    var toastSeq by mutableStateOf(0)
    var showSplash by mutableStateOf(true)

    fun showToast(msg: String) {
        toast = msg to System.currentTimeMillis()
        toastSeq++
    }

    // ------------------------------------------------ Biblioteca (mesmo modelo do Android)
    val storage = AmethystStorage()
    var games by mutableStateOf<List<GameMeta>>(emptyList())
    var profile by mutableStateOf(storage.loadProfile())
    var hubMode by mutableStateOf(true)
    var sysFilter by mutableStateOf("*")
    var gridView by mutableStateOf(true)
    var selectedGameId by mutableStateOf<String?>(null)
    var showProfile by mutableStateOf(false)
    var showSettings by mutableStateOf(false)
    var activeGame: GameMeta? = null
        private set
    private var sessionStartMs = 0L
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Swing)
    private var scraping = false

    fun saveGames(list: List<GameMeta>) {
        games = list
        storage.saveGames(list)
    }

    /** Junta a biblioteca salva com os arquivos novos da pasta de jogos. */
    fun refreshLibrary() {
        if (games.isEmpty()) games = storage.loadGames().filter { File(it.path).isFile }
        scope.launch {
            val list = withContext(Dispatchers.IO) {
                val known = storage.loadGames().filter { File(it.path).isFile }.toMutableList()
                // Regras de nome novas (traduções com "(PT-BR)", cabeçalho completo de GB): refaz os nomes
                // uma vez e busca de novo a capa só dos jogos cujo nome mudou.
                if (settings.namesVersion < NAMES_VERSION) {
                    for (i in known.indices) {
                        val g = known[i]
                        val fresh = storage.describeNew(File(g.path)) ?: continue
                        if (fresh.title == g.title) continue
                        val bytes = RomFiles.readBytes(File(g.path)) ?: continue
                        val headerName = g.title.equals(RomHeader.rawHeader(bytes), ignoreCase = true)
                        if (RomHeader.isPtBr(File(g.path).name) || headerName) known[i] = g.copy(title = fresh.title, metaOk = false)
                    }
                    settings.namesVersion = NAMES_VERSION
                    settings.save()
                }
                val paths = known.map { it.path.lowercase() }.toHashSet()
                val folder = settings.romFolder.takeIf { it.isNotBlank() }?.let(::File)
                if (folder != null && folder.isDirectory) {
                    folder.walkTopDown().maxDepth(3).filter { RomFiles.isRom(it) && it.absolutePath.lowercase() !in paths }.forEach { f ->
                        storage.describeNew(f)?.let { known.add(it.copy(date = f.lastModified())) }
                    }
                }
                known
            }
            saveGames(list)
            scrapeMissing()
        }
    }

    fun addFile(f: File): GameMeta? {
        games.firstOrNull { it.path.equals(f.absolutePath, ignoreCase = true) }?.let { return it }
        // O mesmo jogo (mesmo conteúdo) em outra pasta: abre o que já está na biblioteca, sem repetir.
        val key = storage.contentKey(f)
        if (key != null) {
            val size = key.substringBefore(':').toIntOrNull()
            games.firstOrNull { g ->
                (size == null || g.size == size) && File(g.path).isFile && storage.contentKey(File(g.path)) == key
            }?.let {
                showToast("Esse jogo já está na biblioteca: ${it.title}")
                return it
            }
        }
        val g = storage.describeNew(f)?.copy(date = System.currentTimeMillis()) ?: run {
            showToast("Erro: este arquivo não parece uma ROM de GB, GBC, GBA, Super Nintendo, Master System ou Game Gear")
            return null
        }
        saveGames(games + g)
        scrapeMissing()
        return g
    }

    /** Busca capa, descrição, ano e nota dos jogos que ainda não têm (um de cada vez, em segundo plano). */
    fun scrapeMissing() {
        if (scraping) return
        scraping = true
        scope.launch {
            try {
                while (true) {
                    val g = games.firstOrNull { !it.metaOk } ?: break
                    val res = runCatching { MetadataScraper.scrape(g, storage, false) }.getOrElse { g.copy(metaOk = true) }
                    // Mantém o tempo jogado e o favorito atuais (podem ter mudado durante a busca).
                    saveGames(games.map { if (it.id == res.id) res.copy(playedMs = it.playedMs, fav = it.fav, date = it.date) else it })
                }
            } finally {
                scraping = false
            }
        }
    }

    fun refreshMeta(g: GameMeta) {
        showToast("Buscando capa e informações...")
        scope.launch {
            val res = runCatching { MetadataScraper.scrape(g, storage, true) }.getOrNull() ?: return@launch
            saveGames(games.map { if (it.id == res.id) res.copy(playedMs = it.playedMs, fav = it.fav, date = it.date) else it })
        }
    }

    fun toggleFav(g: GameMeta) = saveGames(games.map { if (it.id == g.id) it.copy(fav = !it.fav) else it })

    fun removeGame(g: GameMeta) {
        // No PC o arquivo da ROM fica onde está: só sai da biblioteca.
        saveGames(games.filterNot { it.id == g.id })
        showToast("Jogo removido da biblioteca (o arquivo continua no disco)")
    }

    fun launch(g: GameMeta) {
        val f = File(g.path)
        if (!f.isFile) {
            showToast("Erro: arquivo não encontrado: ${g.path}")
            return
        }
        val err = emu.open(RomEntry(f, g.title, g.sys))
        if (err != null) {
            showToast("Erro: $err")
            return
        }
        activeGame = g
        selectedGameId = g.id
        sessionStartMs = System.currentTimeMillis()
        paused = false
        screen = Screen.Game
    }

    /** Soma o tempo jogado e marca o jogo como recente (igual ao persistPlaySession do Android). */
    fun persistSession() {
        val g = activeGame ?: return
        val delta = if (sessionStartMs > 0L) (System.currentTimeMillis() - sessionStartMs).coerceAtLeast(0L) else 0L
        sessionStartMs = if (screen == Screen.Game && !paused) System.currentTimeMillis() else 0L
        val cur = games.firstOrNull { it.id == g.id } ?: g
        val updated = cur.copy(playedMs = cur.playedMs + delta, date = System.currentTimeMillis())
        activeGame = updated
        saveGames(games.map { if (it.id == updated.id) updated else it })
    }

    fun pause(p: Boolean) {
        if (p && !paused) persistSession()
        paused = p
        emu.pause(p)
        if (!p && screen == Screen.Game) sessionStartMs = System.currentTimeMillis()
    }

    fun backToLibrary() {
        if (!paused) persistSession()
        emu.close()
        activeGame = null
        sessionStartMs = 0L
        paused = false
        screen = Screen.Home
        hubMode = true
    }

    fun changed() {
        settings.save()
        emu.applySettings()
        settingsVersion++
    }

    fun saveState() {
        if (emu.saveState(stateSlot)) showToast("Estado salvo no espaço ${stateSlot + 1}")
        else showToast("Não consegui salvar o estado")
    }

    fun loadState() {
        if (emu.loadState(stateSlot)) showToast("Estado do espaço ${stateSlot + 1} carregado")
        else showToast("O espaço ${stateSlot + 1} está vazio")
    }
}

enum class Screen { Home, Game }

fun chooseRomFile(): File? {
    val dialog = FileDialog(null as Frame?, "Abrir jogo", FileDialog.LOAD)
    dialog.setFilenameFilter { _, name -> name.substringAfterLast('.').lowercase() in RomFiles.extensions }
    // No Windows o filtro acima não vale no diálogo nativo; o "*.gb;..." resolve.
    dialog.file = "*.gb;*.gbc;*.gba;*.sfc;*.smc;*.sms;*.gg;*.sg;*.zip"
    dialog.isVisible = true
    val name = dialog.file ?: return null
    return File(dialog.directory, name)
}

fun chooseImageFile(): File? {
    val dialog = FileDialog(null as Frame?, "Escolher foto", FileDialog.LOAD)
    dialog.file = "*.png;*.jpg;*.jpeg"
    dialog.isVisible = true
    val name = dialog.file ?: return null
    return File(dialog.directory, name)
}

fun chooseZipFile(): File? {
    val dialog = FileDialog(null as Frame?, "Restaurar backup", FileDialog.LOAD)
    dialog.file = "*.zip"
    dialog.isVisible = true
    val name = dialog.file ?: return null
    return File(dialog.directory, name)
}

fun chooseSaveFile(suggested: String): File? {
    val dialog = FileDialog(null as Frame?, "Salvar backup", FileDialog.SAVE)
    dialog.file = suggested
    dialog.isVisible = true
    val name = dialog.file ?: return null
    return File(dialog.directory, if (name.endsWith(".zip", true)) name else "$name.zip")
}

fun chooseFolder(current: String): File? {
    val chooser = JFileChooser(current.ifBlank { System.getProperty("user.home") })
    chooser.dialogTitle = "Escolher a pasta dos jogos"
    chooser.fileSelectionMode = JFileChooser.DIRECTORIES_ONLY
    return if (chooser.showOpenDialog(null) == JFileChooser.APPROVE_OPTION) chooser.selectedFile else null
}

fun handleKey(app: AppState, e: KeyEvent, toggleFullscreen: () -> Unit): Boolean {
    // Trocando uma tecla nas configurações: a próxima tecla apertada vira a nova tecla da ação.
    app.capturing?.let { action ->
        if (e.type == KeyEventType.KeyDown) {
            if (e.key != Key.Escape) app.assignKey(action, e.key.keyCode)
            app.capturing = null
        }
        return true
    }
    if (app.screen != Screen.Game) {
        if (e.type == KeyEventType.KeyDown && e.key == Key.F11) {
            toggleFullscreen(); return true
        }
        return false
    }
    val emu = app.emu
    val down = e.type == KeyEventType.KeyDown
    if (e.type != KeyEventType.KeyDown && e.type != KeyEventType.KeyUp) return false
    val bits = app.keyBits
    // Alt+Enter também alterna a tela cheia, como em muitos jogos de PC.
    if (down && e.key == Key.Enter && e.isAltPressed) {
        toggleFullscreen(); return true
    }
    bits[e.key.keyCode]?.let { (isDir, bit) ->
        if (isDir) emu.keyDirs = if (down) emu.keyDirs or bit else emu.keyDirs and bit.inv()
        else emu.keyBtns = if (down) emu.keyBtns or bit else emu.keyBtns and bit.inv()
        return true
    }
    if (!down) return false
    when (e.key) {
        Key.Escape, Key.P -> app.pause(!app.paused)
        Key.F5 -> app.saveState()
        Key.F8 -> app.loadState()
        Key.F6 -> { app.stateSlot = (app.stateSlot + 9) % 10; app.showToast("Espaço de estado ${app.stateSlot + 1}") }
        Key.F7 -> { app.stateSlot = (app.stateSlot + 1) % 10; app.showToast("Espaço de estado ${app.stateSlot + 1}") }
        Key.F2 -> { app.emu.reset(); app.showToast("Jogo reiniciado") }
        Key.F11 -> toggleFullscreen()
        else -> return false
    }
    return true
}

fun main(args: Array<String>) {
    if (args.firstOrNull() == CacheTrainer.ARG) {
        CacheTrainer.runTraining()
        kotlin.system.exitProcess(0)
    }
    runCatching { UIManager.setLookAndFeel(UIManager.getSystemLookAndFeelClassName()) }
    val settings = DesktopSettings.load()
    val app = AppState(settings)
    app.refreshLibrary()
    // "Abrir com" do Windows ou arrastar a ROM em cima do Amethyst.exe: o caminho chega como argumento.
    // Salva o jogo mesmo se o Windows fechar o programa sem passar pela janela (desligar, sair da conta).
    Runtime.getRuntime().addShutdownHook(Thread { runCatching { app.persistSession(); app.emu.shutdown() } })
    args.map(::File).firstOrNull { RomFiles.isRom(it) }?.let { f -> app.addFile(f)?.let { app.launch(it) } }
    CacheTrainer.maybeStart { app.screen == Screen.Home }

    application {
        val windowState = rememberWindowState(
            width = settings.windowW.dp,
            height = settings.windowH.dp,
            position = WindowPosition.PlatformDefault,
            // Abre ocupando a tela toda (maximizada); F11 deixa em tela cheia de verdade.
            placement = WindowPlacement.Maximized
        )
        val toggleFullscreen = {
            windowState.placement =
                if (windowState.placement == WindowPlacement.Fullscreen) WindowPlacement.Maximized else WindowPlacement.Fullscreen
        }
        Window(
            onCloseRequest = {
                if (windowState.placement == WindowPlacement.Floating) {
                    settings.windowW = windowState.size.width.value.toInt()
                    settings.windowH = windowState.size.height.value.toInt()
                }
                settings.save()
                app.persistSession()
                app.emu.shutdown()
                exitApplication()
            },
            state = windowState,
            title = "Amethyst",
            icon = painterResource("amethyst.png"),
            onPreviewKeyEvent = { handleKey(app, it, toggleFullscreen) },
        ) {
            app.fullscreen = windowState.placement == WindowPlacement.Fullscreen
            // Pausa sozinho quando a janela perde o foco (pode desligar nas configurações).
            DisposableEffect(window) {
                val listener = object : WindowAdapter() {
                    override fun windowLostFocus(e: WindowEvent?) {
                        app.emu.keyDirs = 0
                        app.emu.keyBtns = 0
                        if (app.screen == Screen.Game && settings.pauseOnFocusLoss && !app.paused) app.pause(true)
                    }
                }
                window.addWindowFocusListener(listener)
                window.minimumSize = java.awt.Dimension(480, 400)
                onDispose { window.removeWindowFocusListener(listener) }
            }
            AmethystTheme {
                AppRoot(app, toggleFullscreen)
            }
        }
    }
}

@Composable
fun AppRoot(app: AppState, toggleFullscreen: () -> Unit) {
    Box(Modifier.fillMaxSize()) {
        when (app.screen) {
            Screen.Home -> HomeScreen(app, toggleFullscreen)
            Screen.Game -> GameScreen(app, toggleFullscreen)
        }
        ToastHost(app, Modifier.align(Alignment.TopCenter))
        AmethystSplash(app.showSplash) { app.showSplash = false }
    }
}
