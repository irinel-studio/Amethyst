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
- `cpp/`: `jni_bridge.cpp` (funções `Java_com_irinelstudio_amethyst_NativeCore_<nome>`), `gb_core` (GB/GBC), `gba_core` (GBA), `audio_engine`, `gl_renderer`

## Build
- Não há `gradlew`. Use `cd android && gradle assembleDebug` (Gradle 8.9, JDK 17, Android SDK).
- Push na `main` faz o GitHub Actions gerar o APK e publicar a Release.

## Regras
- Nunca commitar ROMs, BIOS, saves ou APKs. Não use `git add .`.
- Não fazer merge na `main` sem ordem do dono.
- Mudança de visual de botão só em `ControlsOverlay.kt`; mantenha o modo `simpleStyle` funcionando.
