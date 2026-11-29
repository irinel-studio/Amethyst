# Amethyst

Emulador portátil **100% nativo** para Android (**Game Boy** e **Game Boy Color**), construído em **C++ (NDK)** + **AAudio** + **OpenGL ES 3.0** + **Kotlin (Jetpack Compose)**, com foco em desempenho extremo, latência mínima de áudio e baixo consumo de bateria.

---

## Principais Recursos

- **Núcleo C++ Nativo (NDK `arm64-v8a` / `armeabi-v7a`):**
  - CPU **LR35902** compilada em `-O3` sem overhead de VM/WebView, com suporte a **ROM pura**, **MBC1**, **MBC3** e **MBC5**.
  - Suporte completo a **Game Boy Color Double Speed** (`0xFF4D`), **HDMA/GDMA** e **OAM DMA**.
  - **PPU** com caminhos dedicados (`lineDMG` / `lineCGB`), cache de *tiles* por scanline, cache de paletas CGB e *frameskip* adaptativo automático.
  - **APU** com 4 canais de áudio, filtro Nyquist anti-chiado, escala automática para **Fast Forward** (`2x`/`3x`/`4x`) e motor **AAudio** nativo de baixa latência com *ring buffer* lock-free (`8192` amostras) e decaimento suave em *underrun*.
- **Renderizador OpenGL ES 3.0 (Otimizado para GPUs Mali):**
  - Textura imutável `RGBA8` (`160×144`) renderizada em 1 *draw call* com *fullscreen triangle* e `GLSurfaceView` dedicado.
  - Efeitos em shader para **Scanlines**, **Grade LCD**, filtro **Pixelado / Suave**, ajuste de aspecto e **4 paletas clássicas de DMG** (Verde Pocket, Cinza Clássico, Âmbar, Roxo Ametista).
- **Interface Jetpack Compose inspirada no Daijishō:**
  - Hub inicial de consoles com seleção entre **Game Boy Color** e **Game Boy**.
  - Biblioteca com visualização em **Carrossel** ou **Grade**, busca em tempo real, **Favoritos**, ordenação (*Recentes*, *A–Z*, *Mais jogados*, *Nota*) e importação em lote via **Android SAF** (arquivos ou pastas inteiras).
  - Renomeação automática pelo título interno do *header* da ROM e busca automática de capa oficial (**Libretro Thumbnails**), sinopse, ano e nota (**Wikipédia / Wikidata**).
- **Controles 3D, Editor de Layout, Gamepad e Perfil:**
  - D-pad 3D, botões táteis A/B, Select/Start, **Fast Forward (`#ffb`)** e suporte nativo a **controles Bluetooth/USB** (Gamepad físico).
  - **Editor de Layout Interativo** para mover e redimensionar individualmente a tela do jogo e cada botão na tela.
  - **Trainer Card (Perfil Retrô)** com foto personalizada ou 4 avatares em *pixel art*, nível, 6 insígnias, jogo favorito por tempo de jogo, tabela de uso e exportação em PNG.
  - **Save States** binários em C++, persistência automática de **SRAM** e *KeepScreenOn* durante o jogo.

---

## Estrutura do Projeto

```text
├── CONTEXT.md                                 # Documentação técnica e guia de continuidade
├── .github/workflows/build-apk.yml            # Compilação automática do APK via GitHub Actions
└── android/                                   # Projeto Android Nativo (Kotlin + Compose + C++ NDK)
    ├── build.gradle.kts
    └── app/
        ├── build.gradle.kts
        └── src/main/
            ├── AndroidManifest.xml
            ├── cpp/                           # Núcleo do emulador em C++ NDK
            │   ├── CMakeLists.txt
            │   ├── gb_core.hpp / gb_core.cpp
            │   ├── audio_engine.hpp / audio_engine.cpp
            │   ├── gl_renderer.hpp / gl_renderer.cpp
            │   └── jni_bridge.cpp
            ├── java/com/irinelstudio/amethyst/
            │   ├── NativeCore.kt              # Ponte JNI Kotlin <-> C++
            │   ├── Models.kt                  # Persistência, Header Parser e Scraper
            │   ├── GameSurface.kt             # Loop de emulação + OpenGL ES 3.0
            │   ├── ControlsOverlay.kt         # Controles táteis 3D e Editor de Layout
            │   ├── HomeScreens.kt             # Hub, Biblioteca, Configurações e Perfil
            │   └── MainActivity.kt            # Activity principal, SAF e Gamepad físico
            └── res/                           # Ícone adaptativo e temas
```

---

## Como Compilar e Instalar no Android

### Via GitHub Actions (Automático)
1. Faça *push* para a branch `main` ou dispare o workflow **`Build Amethyst APK`** na aba **Actions**.
2. Baixe o artefato **`Amethyst-APK`** (`Amethyst-release.apk`) ou o APK publicado em **Releases** e instale no aparelho (Android 8.0+ / API 26+).

### Compilação Local (Android Studio / Gradle)
```bash
cd android
gradle assembleRelease
```

---

## Aviso Legal

Este repositório contém **apenas o código do emulador**. Nenhuma ROM comercial ou arquivo de BIOS proprietário acompanha o projeto. Utilize apenas jogos *homebrew* ou backups de sua própria posse legal.
