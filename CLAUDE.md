# Amethyst

Emulador GB/GBC/GBA para Android. Núcleos em C++17 (NDK), interface em Kotlin + Jetpack Compose. Pacote `com.irinelstudio.amethyst`. Responda ao Irinel em português, em frases curtas.

## Para não se perder
- Os arquivos são grandes. **Não leia arquivo inteiro**: ache a função com `grep -n` e leia só o trecho.
- Mexendo na interface? Não abra `cpp/`. Mexendo no núcleo? Não abra os `.kt`.

## Onde fica cada coisa
Kotlin em `android/app/src/main/java/com/irinelstudio/amethyst/`, C++ em `android/app/src/main/cpp/`.
- `ControlsOverlay.kt`: controles na tela e editor de layout. Botões: `Dpad3D`, `ActionButton3D`, `ShoulderButton3D`, `PillButton3D`, `TopIconButton3D`. O visual 3D é o `Raised3D`.
- `HomeScreens.kt`: hub, biblioteca, `SettingsModal`, `ProfileModal`.
- `Models.kt`: `AppSettings` (configurações), `AmethystStorage` (disco), `RomHeader`, `MetadataScraper`.
- `MainActivity.kt`: ciclo de vida, importar ROM, saves, gamepad (`dispatchKeyEvent`).
- `GameSurface.kt`: tela do jogo (OpenGL). `NativeCore.kt` + `jni_bridge.cpp`: ponte Kotlin e C++.
- Núcleos: `gb_core.cpp` (GB/GBC), `gba_core.cpp` (GBA). Som: `audio_engine.cpp`. Vídeo: `gl_renderer.cpp`.

## Compilar
- Sem `gradlew`. Use o `gradle` 8.9 instalado e JDK 17. Rode em `android/`: `gradle assembleDebug` e `gradle lint`.
- O Android SDK está só no PC do Irinel (`%LOCALAPPDATA%\Android\Sdk`). A nuvem não compila.
- Push na `main` gera o APK e a Release pelo GitHub Actions.

## Regras
- **Nunca** commitar ROMs, BIOS, saves ou APKs. Não use `git add .`.
- No PC, só mexer em `Documents\Amethist` e no emulador. Não apagar nada nem fazer merge sem ordem do Irinel.
