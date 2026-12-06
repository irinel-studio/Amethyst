package com.irinelstudio.amethyst.desktop

import androidx.compose.ui.ImageComposeScene
import androidx.compose.ui.unit.Density
import java.io.File
import java.lang.management.ManagementFactory

/**
 * Cache de classes do Java (CDS) feito no PC do jogador.
 *
 * O cache só vale para a pasta exata onde o app está, então não dá para mandar pronto no instalador.
 * Na 1ª vez que o app abre, com a tela inicial parada, um segundo processo sem janela desenha a tela
 * inicial fora da tela e grava app/amethyst.jsa ao fechar. Da 2ª abertura em diante o Java carrega
 * as classes de uma vez desse arquivo (o Amethyst.cfg já aponta para ele).
 */
object CacheTrainer {
    const val ARG = "--treino-cache"

    /** Pasta "app" do jpackage (onde ficam os .jar e o Amethyst.cfg); null fora do app empacotado. */
    private fun appDir(): File? {
        if (System.getProperty("jpackage.app-path") == null) return null
        val jar = System.getProperty("java.class.path").split(File.pathSeparator).firstOrNull() ?: return null
        return File(jar).parentFile?.takeIf { it.isDirectory && it.canWrite() }
    }

    /** Identifica a versão do app: muda quando os .jar mudam (atualização), e aí o cache é refeito. */
    private fun fingerprint(): String {
        val cp = System.getProperty("java.class.path")
        val jars = cp.split(File.pathSeparator).joinToString("|") { File(it).let { f -> "${f.name}:${f.length()}:${f.lastModified()}" } }
        return "${System.getProperty("java.vm.version")}\n$cp\n$jars"
    }

    /** Chamado pelo app normal, um tempo depois de abrir. Não faz nada se o cache já está certo. */
    fun maybeStart(isIdle: () -> Boolean) {
        val dir = appDir() ?: return
        val jsa = File(dir, "amethyst.jsa")
        val id = File(dir, "amethyst.jsa.id")
        val fp = fingerprint()
        if (jsa.isFile && id.isFile && runCatching { id.readText() }.getOrNull() == fp) return
        Thread({
            runCatching {
                // Espera a tela inicial ficar pronta e o jogador não estar jogando.
                Thread.sleep(20_000)
                var waited = 0
                while (!isIdle() && waited < 600) { Thread.sleep(5_000); waited += 5 }
                val out = File(dir, "amethyst.jsa.new")
                out.delete()
                // O Java embutido não tem java.exe: o build põe ao lado do app um segundo lançador,
                // AmethystCache.exe, com o mesmo classpath e a opção que grava o cache ao fechar.
                val exe = System.getProperty("jpackage.app-path")?.let { File(it).parentFile }
                val launcher = listOf("AmethystCache.exe", "AmethystCache").map { File(exe, it) }.firstOrNull { it.isFile }
                val cmd = if (launcher != null) listOf(launcher.absolutePath) else {
                    val java = File(System.getProperty("java.home"), "bin/" + if (isWindows()) "javaw.exe" else "java")
                    if (!java.isFile) return@runCatching
                    val flags = ManagementFactory.getRuntimeMXBean().inputArguments.filterNot {
                        it.startsWith("-splash:") || it.startsWith("-XX:SharedArchiveFile") ||
                            it.startsWith("-Xshare") || it.contains("AutoCreateSharedArchive")
                    }
                    buildList {
                        add(java.absolutePath)
                        addAll(flags)
                        add("-XX:ArchiveClassesAtExit=${out.absolutePath}")
                        add("-cp"); add(System.getProperty("java.class.path"))
                        add("com.irinelstudio.amethyst.desktop.MainKt")
                        add(ARG)
                    }
                }
                val p = ProcessBuilder(cmd).redirectErrorStream(true)
                    .redirectOutput(ProcessBuilder.Redirect.DISCARD).start()
                val code = p.waitFor()
                if (code == 0 && out.isFile && out.length() > 1_000_000) {
                    jsa.delete()
                    if (out.renameTo(jsa)) id.writeText(fp)
                } else out.delete()
            }
        }, "amethyst-cache").apply { isDaemon = true; priority = Thread.MIN_PRIORITY }.start()
    }

    private fun isWindows() = System.getProperty("os.name").lowercase().contains("win")

    /** O processo de treino: desenha as telas principais fora da tela, sem janela, e fecha. */
    fun runTraining() {
        val settings = DesktopSettings.load()
        val app = AppState(settings)
        // Só lê a biblioteca: o treino não grava nada nos dados do jogador.
        app.games = app.storage.loadGames().filter { File(it.path).isFile }
        val scene = ImageComposeScene(1366, 720, Density(1f)) {
            AmethystTheme { AppRoot(app) {} }
        }
        var t = 0L
        fun frames(n: Int) = repeat(n) { scene.render(t); t += 16_666_667L }
        frames(240) // animação de entrada + hub
        app.hubMode = false; frames(30) // biblioteca
        app.showSettings = true; frames(30)
        app.showSettings = false; app.showProfile = true; frames(30)
        scene.close()
    }
}
