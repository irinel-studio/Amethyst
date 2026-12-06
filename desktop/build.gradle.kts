import org.jetbrains.compose.desktop.application.dsl.TargetFormat

plugins {
    kotlin("jvm") version "2.1.0"
    id("org.jetbrains.kotlin.plugin.compose") version "2.1.0"
    id("org.jetbrains.compose") version "1.7.3"
}

group = "com.irinelstudio.amethyst"
version = "4.0.3"

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

java {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
}

dependencies {
    implementation(compose.desktop.currentOs)
    implementation(compose.material3)
    implementation(compose.materialIconsExtended)
    implementation("org.json:json:20240303")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-swing:1.9.0")
}

compose.desktop {
    application {
        mainClass = "com.irinelstudio.amethyst.desktop.MainKt"
        // Memória: o coletor Serial usa menos RAM e menos threads que o G1 padrão, e o app é pequeno.
        jvmArgs += listOf(
            "-XX:+UseSerialGC",
            "-Xms32m",
            "-Xmx384m",
            "-Dfile.encoding=UTF-8",
            // Mostra o logo na hora em que o .exe é aberto, antes do Java terminar de carregar.
            "-splash:\$APPDIR/resources/splash.png",
            // Abrir mais rápido: o app grava as classes já carregadas em amethyst.jsa (ao lado dos .jar,
            // ver CacheTrainer.kt) e da 2ª abertura em diante o Java carrega tudo de uma vez dele.
            // Se o arquivo ainda não existe, o Java só ignora.
            "-XX:SharedArchiveFile=\$APPDIR/amethyst.jsa",
            "-Xshare:auto",
        )

        buildTypes.release.proguard {
            // Tira do pacote as classes que o app não usa (os ícones do Material são a maior parte).
            // A versão padrão (7.2) não lê as classes do Java 21.
            version.set("7.6.0")
            configurationFiles.from(project.file("proguard-rules.pro"))
            obfuscate.set(false)
            // Só remove o que não é usado: a "otimização" do ProGuard quebra as coroutines do Kotlin.
            optimize.set(false)
        }

        nativeDistributions {
            // amethyst.dll (núcleos em C++) entra aqui: resources/windows/amethyst.dll.
            appResourcesRootDir.set(project.layout.projectDirectory.dir("resources"))
            targetFormats(TargetFormat.Exe)
            packageName = "Amethyst"
            packageVersion = "4.0.3"
            description = "Emulador de Game Boy, Game Boy Color e Game Boy Advance"
            vendor = "Irinel Studio"
            copyright = "© 2026 Irinel Studio. Licença GNU GPL v3."
            licenseFile.set(project.rootDir.resolve("../LICENSE"))
            modules("java.desktop", "java.management", "java.naming", "jdk.unsupported")

            windows {
                iconFile.set(project.layout.projectDirectory.file("icon/amethyst.ico"))
                menuGroup = "Amethyst"
                shortcut = true
                menu = true
                dirChooser = true
                perUserInstall = true
                // Mantém o mesmo código de instalação entre versões, para o instalador atualizar em vez de duplicar.
                upgradeUuid = "6f3d2c1e-8a4b-4e0f-9b7a-2d5c8e1f4a37"
            }
        }
    }
}
