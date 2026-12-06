package com.irinelstudio.amethyst.desktop

import androidx.compose.runtime.Composable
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
class AppState(val settings: DesktopSettings) {
    val emu = Emulator(settings)
    var screen by mutableStateOf(Screen.Home)
    var toast by mutableStateOf<Pair<String, Long>?>(null)
    var library by mutableStateOf<List<RomEntry>>(emptyList())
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

    fun showToast(msg: String) {
        toast = msg to System.currentTimeMillis()
    }

    fun refreshLibrary() {
        val fromFolder = settings.romFolder.takeIf { it.isNotBlank() }?.let { RomFiles.scanFolder(File(it)) } ?: emptyList()
        val known = fromFolder.map { it.file.absolutePath }.toHashSet()
        val recents = settings.recent.map(::File).filter { it.isFile && it.absolutePath !in known }.map(RomFiles::describe)
        library = recents + fromFolder
    }

    fun play(entry: RomEntry) {
        val err = emu.open(entry)
        if (err != null) {
            showToast(err)
            return
        }
        settings.addRecent(entry.file.absolutePath)
        settings.save()
        paused = false
        screen = Screen.Game
    }

    fun pause(p: Boolean) {
        paused = p
        emu.pause(p)
    }

    fun backToLibrary() {
        emu.close()
        paused = false
        screen = Screen.Home
        refreshLibrary()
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
    dialog.file = "*.gb;*.gbc;*.gba;*.zip"
    dialog.isVisible = true
    val name = dialog.file ?: return null
    return File(dialog.directory, name)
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
    runCatching { UIManager.setLookAndFeel(UIManager.getSystemLookAndFeelClassName()) }
    val settings = DesktopSettings.load()
    val app = AppState(settings)
    app.refreshLibrary()
    // "Abrir com" do Windows ou arrastar a ROM em cima do Amethyst.exe: o caminho chega como argumento.
    // Salva o jogo mesmo se o Windows fechar o programa sem passar pela janela (desligar, sair da conta).
    Runtime.getRuntime().addShutdownHook(Thread { runCatching { app.emu.shutdown() } })
    args.map(::File).firstOrNull { RomFiles.isRom(it) }?.let { app.play(RomFiles.describe(it)) }

    application {
        val windowState = rememberWindowState(
            width = settings.windowW.dp,
            height = settings.windowH.dp,
            position = WindowPosition.PlatformDefault
        )
        val toggleFullscreen = {
            windowState.placement =
                if (windowState.placement == WindowPlacement.Fullscreen) WindowPlacement.Floating else WindowPlacement.Fullscreen
        }
        Window(
            onCloseRequest = {
                if (windowState.placement == WindowPlacement.Floating) {
                    settings.windowW = windowState.size.width.value.toInt()
                    settings.windowH = windowState.size.height.value.toInt()
                }
                settings.save()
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
    when (app.screen) {
        Screen.Home -> HomeScreen(app)
        Screen.Game -> GameScreen(app, toggleFullscreen)
    }
    ToastHost(app)
}
