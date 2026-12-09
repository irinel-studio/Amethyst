# CLAUDE.md — Amethyst

Emulador GB/GBC/GBA para Android: núcleos em C++17 (NDK) e UI em Kotlin + Jetpack Compose. Responda em **português**.

## Onde fica cada coisa — `android/app/src/main/`
Arquivos grandes: não leia inteiros. Ache a função com `grep -n` e leia só o trecho.

- `java/com/irinelstudio/amethyst/`
  - `MainActivity.kt`: ciclo de vida, rodar o jogo, saves, importar ROMs, gamepad físico (`dispatchKeyEvent`)
  - `ControlsOverlay.kt`: controles na tela e editor de layout (`Dpad3D`, `ActionButton3D`, `Raised3D`…)
  - `HomeScreens.kt`: hub, biblioteca, configurações (`SettingsModal`), perfil
  - `Models.kt`: `AppSettings` (todas as configs), `AmethystStorage` (persistência), `RomHeader`, `MetadataScraper`
  - `GameSurface.kt`: GLSurfaceView e rewind
  - `NativeCore.kt`: `external fun` da ponte JNI
- `cpp/`: `jni_bridge.cpp` (funções `Java_com_irinelstudio_amethyst_NativeCore_<nome>`), `gb_core` (GB/GBC), `gba_core` (GBA), `snes_*` (SNES), `sms_core` + `sms_z80.hpp` (Master System e Game Gear: sistemas `sms` e `gg`, `forceModel` 5 e 6), `audio_engine`, `gl_renderer`

## Versão de PC (Windows) — `desktop/`
- Kotlin + Compose para Desktop; os núcleos C++ são os mesmos de `android/app/src/main/cpp` (compilados como `amethyst.dll`).
- `native/desktop_bridge.cpp`: ponte JNI do PC (`Java_com_irinelstudio_amethyst_desktop_NativeCore_<nome>`). O som é tocado pelo Kotlin (Java Sound) e o vídeo é desenhado pelo Compose; não há OpenGL nem AAudio no PC.
- `src/main/kotlin/com/irinelstudio/amethyst/ui/`: cópias adaptadas de `UiKit.kt`, `HomeScreens.kt` (hub, biblioteca, perfil) e parte de `Models.kt` do Android. `AmethystStorage.kt` é a versão de PC (ROMs ficam onde o jogador deixou, dados em `%APPDATA%\Amethyst`).
- `src/main/kotlin/com/irinelstudio/amethyst/desktop/`: janela, tela de jogo, configurações, teclas (`Bindings.kt`) e emulador (`Emulator.kt`).
- `audio_engine` tem partes `#if defined(__ANDROID__)`: o resto é comum aos dois.
- Build do .exe: `.github/workflows/build-windows.yml` (MinGW + `gradle packageExe createDistributable` em `desktop/`).

## Build
- Não há `gradlew`. Use `cd android && gradle assembleDebug` (Gradle 8.9, JDK 17, Android SDK).
- Push na `main` faz o GitHub Actions gerar o APK e publicar a Release.

## Regras
- Nunca commitar ROMs, BIOS, saves ou APKs. Não use `git add .`.
- Não fazer merge na `main` sem ordem do dono.
- Mudança de visual de botão só em `ControlsOverlay.kt`; mantenha o modo `simpleStyle` funcionando.
