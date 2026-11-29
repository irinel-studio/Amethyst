# Contexto Técnico — Amethyst (100% Nativo)

> Documento de referência para dar continuidade ao desenvolvimento do **Amethyst** em qualquer ambiente ou assistente de IA sem perda de contexto técnico.

---

## 1. Visão Geral e Arquitetura

A partir da versão **2.0.0**, o **Amethyst** foi reescrito do zero como aplicativo **100% nativo para Android** (substituindo o antigo wrapper WebView, preservado localmente no arquivo de backup `Amethyst_WebView_Backup.zip` fora do repositório):

- **Núcleo do Emulador (`android/app/src/main/cpp/`):** C++17 compilado com NDK (`-O3 -DNDEBUG -fno-exceptions -fno-rtti`) para `arm64-v8a` e `armeabi-v7a`.
- **Áudio (`audio_engine.cpp`):** **AAudio** (`<aaudio/AAudio.h>`, `minSdk = 26`) com *ring buffer* estéreo lock-free (`8192` quadros) e decaimento suave (`* 0.96f`) em *underrun*.
- **Vídeo (`gl_renderer.cpp` + `GameSurface.kt`):** **OpenGL ES 3.0** com textura imutável `GL_RGBA8` (`160×144`), *fullscreen triangle* e shader otimizado para GPUs Mali.
- **Interface (`android/app/src/main/java/com/irinelstudio/amethyst/`):** **Kotlin + Jetpack Compose** (Material 3 / Compose BOM `2024.11.00`), sem bibliotecas pesadas de rede ou imagem (`HttpURLConnection`, `org.json`, `BitmapFactory`).
- **Privacidade/Legal (`.gitignore`):** `Roms/`, `*.gb`, `*.gbc`, `*.zip`, `*.apk` e artefatos de build são ignorados para nunca versionar ROMs comerciais.

---

## 2. Módulos C++ NDK (`android/app/src/main/cpp/`)

### A. `gb_core.hpp` / `gb_core.cpp` (`GbCore`)
- **CPU `LR35902`:** busca direta em ROM/VRAM/WRAM/HRAM com *lookup* rápido de bancos, suporte a CGB *Double Speed* (`0xFF4D` + `STOP`), OAM DMA (`0xFF46`) e HDMA/GDMA (`0xFF51`–`0xFF55`).
- **Mappers:** ROM pura, **MBC1**, **MBC3** e **MBC5** com controle de banco SRAM (`saveRam` / `sramDirty`).
- **PPU:** caminhos separados `lineDMG(y)` e `lineCGB(y)`, 4 paletas DMG, cache de paletas CGB e *frameskip* configurável (`skipMode`: Auto / Off / `1` / `2`).
- **APU:** 4 canais completos (*Pulse 1*, *Pulse 2*, *Wave*, *Noise*) com multiplicador de velocidade (`ffMul` = `1x`/`2x`/`3x`/`4x`) mantendo o som ativo durante o *Fast Forward* e silenciamento acima de Nyquist.
- **Save States:** serialização binária compacta em `saveState()` / `loadState()` com cabeçalho mágico `0x414D5331` (`AMS1`).

### B. `audio_engine.hpp` / `audio_engine.cpp` (`AudioEngine`)
- Fluxo `AAudioStream` em `AAUDIO_FORMAT_PCM_FLOAT` estéreo (`44100 Hz`), `AAUDIO_PERFORMANCE_MODE_LOW_LATENCY`, callback direto no thread de áudio lendo do *ring buffer* sem alocação.

### C. `gl_renderer.hpp` / `gl_renderer.cpp` (`GlRenderer`)
- Textura única `160×144` `GL_RGBA8` atualizada via `glTexSubImage2D`.
- Uniforms do shader: `uFx` (`0` = limpo, `1` = scanlines, `2` = grade LCD), `uAspect`, `uTex`, filtro `GL_NEAREST` / `GL_LINEAR`.

### D. `jni_bridge.cpp` + `NativeCore.kt`
- Expõe criação/destruição do contexto nativo, `loadRom`, `stepFrame`, `renderGl`, `setButton`, `setSpeed`, `setPalette`, `setFrameskip`, `setAudioEnabled`, `saveState` / `loadState`, `getSram` / `loadSram`.

---

## 3. Módulos Kotlin / Jetpack Compose

- **`Models.kt`:**
  - Estruturas `GameMeta`, `LayoutItem`, `AppSettings`, `ProfileData`, `RomHeader`.
  - `AmethystStorage`: gerencia arquivos `.gb`/`.gbc`, `.sav` (SRAM), `.sta` (Save States), capas cacheadas e JSON de biblioteca/configurações/perfil em `filesDir`.
  - `MetadataScraper`: consulta `libretro-thumbnails`, **Wikipédia** e **Wikidata** via `HttpURLConnection`.
- **`GameSurface.kt`:**
  - `GameGlSurface` (`GLSurfaceView` ES 3.0) + `AmethystRenderer` com passo temporal fixo (`59.7275 Hz`), suporte a *Fast Forward* sem travar o loop de renderização e salvamento periódico de SRAM.
- **`ControlsOverlay.kt`:**
  - D-pad 3D, botões A/B, Select/Start, botão `#ffb` de *Fast Forward* e botão de Menu.
  - **Editor de Layout** com arraste (`detectDragGestures`) e redimensionamento de cada botão e da área da tela.
- **`HomeScreens.kt` & `MainActivity.kt`:**
  - `ConsoleHubView` (seleção **Game Boy Color** / **Game Boy**), biblioteca **Carrossel / Grade**, **SettingsModal** (importação SAF de arquivos/pastas, vídeo, som, sistema), **ProfileModal** (Trainer Card + exportação PNG via `Canvas`).
  - `MainActivity`: tratamento de Gamepad físico (`dispatchKeyEvent` / `dispatchGenericMotionEvent`), `OnBackPressedCallback` e ciclo de vida (`onPause` salva SRAM e pausa emulação/áudio).
