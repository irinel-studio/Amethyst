# Amethyst
Emulador GB/GBC/GBA/SNES/SMS/GG. Núcleos C++17 (NDK) + UI Kotlin/Compose. Responda em **português**.
Arquivos grandes: `grep -n` e leia só o trecho.

## Android — `android/app/src/main/`
- `java/com/irinelstudio/amethyst/`: `MainActivity.kt` (ciclo de vida, saves, ROMs, gamepad), `ControlsOverlay.kt` (controles/editor), `HomeScreens.kt` (hub, biblioteca, `SettingsModal`), `Models.kt` (`AppSettings`, `AmethystStorage`), `GameSurface.kt`, `NativeCore.kt` (JNI)
- `cpp/`: `jni_bridge.cpp` (`Java_com_irinelstudio_amethyst_NativeCore_*`), `gb_core`, `gba_core`, `snes_*`, `sms_core`+`sms_z80.hpp` (sms/gg, `forceModel` 5/6), `audio_engine`, `gl_renderer`

## PC — `desktop/`
- Mesmos núcleos C++ (`amethyst.dll`). Ponte: `native/desktop_bridge.cpp`. Sem OpenGL/AAudio: som em Kotlin, vídeo no Compose.
- `src/main/kotlin/.../ui/`: cópias adaptadas do Android; `desktop/`: janela, jogo, `Bindings.kt`, `Emulator.kt`.
- `audio_engine`: trechos `#if defined(__ANDROID__)`.

## Build e testes
- Sem `gradlew`: `cd android && gradle assembleDebug` (Gradle 8.9, JDK 17).
- Testes de núcleo: `tools/*/` (`run.sh`/`build.sh`).
- Release: push na `main` → `.github/workflows/build-apk.yml` (APK + Release); PC: `build-windows.yml`.

## Regras
- Nunca commitar ROMs, BIOS, saves ou APKs. Não usar `git add .`.
- Não fazer merge na `main` sem ordem do dono.
- Visual de botão só em `ControlsOverlay.kt`; manter `simpleStyle` funcionando.
