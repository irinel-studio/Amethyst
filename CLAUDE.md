# CLAUDE.md — Amethyst

Emulador GB / GBC / GBA para Android. C++17 (NDK) nos núcleos + Kotlin/Jetpack Compose na UI.
Pacote: `com.irinelstudio.amethyst` · minSdk 26 · target/compile 35 · Kotlin 2.0.21 · Compose BOM 2024.11.

## Regras para economizar tokens
- **Não leia arquivos inteiros.** Os `.kt` e `.cpp` são grandes (1–2,7 mil linhas). Use `grep -n` pelo nome da função listada abaixo e leia só o trecho (`offset`/`limit`).
- Os números de linha abaixo são aproximados (`~`); confie no nome, não na linha.
- Ignore `android/app/build/`, `android/app/.cxx/`, `android/.gradle/`.
- Responda ao dono em **português**.

## Build
- Não há `gradlew` no repo. Local: Gradle 8.9 (`C:\Users\josei\tools\gradle-8.9\bin\gradle`), JDK 17.
- SDK em `%LOCALAPPDATA%\Android\Sdk` (defina `ANDROID_HOME` se o Gradle não achar).
- `cd android && gradle assembleDebug` → `app/build/outputs/apk/debug/app-debug.apk` (id `com.irinelstudio.amethyst.debug`, inclui x86_64 p/ emulador).
- `gradle lint` → hoje falha com erros antigos: `RestrictedApi` em `MainActivity.dispatchKeyEvent` e `ProduceStateDoesNotAssignValue` em `HomeScreens.rememberDiskBitmap` (falsos positivos).
- CI: `.github/workflows/build-apk.yml` (push na main → APK release + debug + GitHub Release). `versionCode` = `GITHUB_RUN_NUMBER + 10`.
- Emulador local: AVD `AmethystTest`; se crashar na GPU use `-gpu swiftshader_indirect -no-window`.

## Regras
- **Nunca** commitar ROMs, BIOS, saves ou APKs (`.gitignore` bloqueia `Roms/ *.gb *.gbc *.gba *.nes *.sfc *.smc *.zip *.apk`; **não** bloqueia `.nds`, saves nem `android/app/.cxx/`). Não use `git add .`: adicione só o que mudou. Projeto é clean-room.
- No PC do Irinel, só mexer dentro de `Documents\Amethist` e do emulador. Não procurar nem copiar ROMs ou documentos de outras pastas sem pedir. Não apagar nada por conta própria.
- Não fazer merge de PR sem ordem do Irinel.
- No PC, o modo automático de permissões barra `git push` se o pedido não for explícito. A sessão da nuvem publica o código; o PC compila e testa. A nuvem não tem Android SDK, então não compila.

## Mapa do código — `android/app/src/main/`

### Kotlin — `java/com/irinelstudio/amethyst/`
| Arquivo | O que tem | Pontos de entrada |
|---|---|---|
| `NativeCore.kt` (~50) | Todas as `external fun` (ponte JNI) | `loadRom`, `runFrame`, `setInput`, `saveState/loadState`, `gl*`, `startAudio`, link (`startLink`, `*2`) |
| `MainActivity.kt` (~1350) | Ciclo de vida, UI raiz (`setContent` em `onCreate` ~233–735), jogo, saves, SAF, gamepad | `launchGame` ~845, `pauseGame`, `exitToHome`, `saveSlot/loadSlot`, `triggerRewind`, `startLinkSession`, `importFolder/importUris/importDocumentFiles` ~1070, `exportTrainerCardPng`, `dispatchKeyEvent` ~1239 (gamepad + remapeamento), `dispatchGenericMotionEvent`, `applyFullscreen` |
| `ControlsOverlay.kt` (~1040) | Controles na tela + editor de layout | `ControlsAndEditorOverlay` ~68; botões 3D: `Dpad3D`, `ActionButton3D`, `Raised3D`, `ShoulderButton3D`, `PillButton3D`, `TopIconButton3D` |
| `HomeScreens.kt` (~2250) | Hub, biblioteca, configurações, perfil | `AmethystHomeScreen` ~147, `ConsoleHubView`, `ConsoleCard`, `GameCard`, `SettingsModal` ~787 (abas por `when`: "Jogo" ~990, "Controles" ~1237, "Vídeo" ~1304, "Áudio" ~1394, "Sistema" ~1417), `ProfileModal` ~1559 (Trainer Card), helpers `Set*` no fim (~2080+) |
| `Models.kt` (~1280) | Dados, persistência, parser de header, scraper | `GameMeta`, `LayoutItem`, `AppSettings` ~53 (todas as configs), `ProfileData`, `RomHeader` ~150, `AppLog`, `AmethystStorage` ~411 (arquivos, ROMs, SRAM, states, capas), `MetadataScraper` ~1106 (Libretro Thumbnails) |
| `GameSurface.kt` (~190) | GLSurfaceView / renderer | `RewindBuffer`, `AmethystRenderer`, `applyMaliSurfaceScale`, `GameGlSurface` |

### C++ — `cpp/`
| Arquivo | O que tem |
|---|---|
| `jni_bridge.cpp` (~575) | Implementa cada `NativeCore` como `Java_com_irinelstudio_amethyst_NativeCore_<nome>`; estado global em `namespace {}` |
| `gb_core.hpp/.cpp` (~1500) | `GbCore`: CPU LR35902, MBC1/2/3/5, PPU, APU, CGB, link cable |
| `gba_core.hpp/.cpp` (~3000) | `namespace gba`: `Bus` (memória, DMA, timers, saves), `CPU` (ARM7TDMI), `GBA`; HLE BIOS |
| `audio_engine.hpp/.cpp` | `AudioEngine` (AAudio, filtros) |
| `gl_renderer.hpp/.cpp` | `GlRenderer` (shaders fast-path / filtros) |
| `triple_video_buffer.hpp` | `TripleVideoBuffer` lock-free |
| `CMakeLists.txt` | Build nativo |

## Convenções de UI
- Todos os botões 3D usam `Raised3D` (poço escuro, borda roxa, lateral extrudada, tampa roxa com brilho). Cores: tampa `9A76DC → 6A46AC → 583A94`, borda `4B3A7C → 2A1F47`, texto `23183A`.
- Cada botão tem um modo `simpleStyle` (plano): mantenha-o funcionando ao mudar o visual.
- No `Dpad3D` o desenho (Canvas) é separado da detecção de toque: não misture.

## Receitas rápidas
- **Nova função nativa:** `external fun` em `NativeCore.kt` → `Java_com_irinelstudio_amethyst_NativeCore_<nome>` em `jni_bridge.cpp` → núcleo.
- **Nova configuração:** campo em `AppSettings` (Models.kt) → persistência em `AmethystStorage` → UI na aba certa de `SettingsModal` (HomeScreens.kt) → aplicar em `MainActivity.updateSettings`.
- **Visual de botão:** só `ControlsOverlay.kt` (funções `*3D`). Posição padrão: `.align(...)` + padding dentro de `ControlsAndEditorOverlay`; o ajuste do usuário é um `LayoutItem(x, y em % da tela, s = escala)` salvo por `AmethystStorage` (`parseLayout`, Models.kt), separado para retrato/paisagem.
- **Entrada física:** `MainActivity.dispatchKeyEvent` / `dispatchGenericMotionEvent` → `pushInput` → `NativeCore.setInput`.
