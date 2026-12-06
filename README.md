# Amethyst

> **Aviso:** Este aplicativo não é afiliado, associado, autorizado ou endossado pela Nintendo Co., Ltd.

Emulador portátil **100% nativo** para Android (**Game Boy**, **Game Boy Color** e **Game Boy Advance**), construído do zero em **C++17 (NDK)** + **AAudio** + **OpenGL ES 3.0** + **Kotlin (Jetpack Compose)**, com foco em compatibilidade, áudio cristalino e desempenho máximo em GPUs **ARM Mali** e dispositivos de entrada.

---

## Principais Recursos

### Núcleos Nativos C++ (`arm64-v8a` / `armeabi-v7a`)
- **Game Boy Advance (`gba_core`):**
  - CPU **ARM7TDMI** (ARM + Thumb) com HLE BIOS própria (e suporte opcional a `gba_bios.bin` de 16 KB fornecida pelo usuário).
  - PPU completa (Modos 0–5, sprites normais e afins, janelas, mosaico, efeitos de *alpha blending* e *fade*).
  - **APU** com Direct Sound A/B (FIFO + DMA1/DMA2 + Timers) + 4 canais PSG, filtro Butterworth de 2ª ordem e bloqueador de DC.
  - Suporte completo a saves **SRAM (32 KB)**, **Flash 64 KB / 128 KB**, **EEPROM (4-bit / 14-bit)** e **RTC (Relógio em Tempo Real)**.
- **Game Boy & Game Boy Color (`gb_core`):**
  - CPU **LR35902** otimizada com mapa de páginas O(1) para leitura e escrita direta em WRAM (`readPage_` / `writePage_`), suporte a **ROM pura**, **MBC1**, **MBC2**, **MBC3 (+ RTC)** e **MBC5**.
  - Suporte a **CGB Double Speed**, **HDMA/GDMA**, **OAM DMA** e **Link Cable Local** em tela dividida / PiP para dois jogadores no mesmo aparelho.
  - **APU** de 4 canais com LUT sem divisões em ponto flutuante (`invPeriod_`), filtro selecionável (*Nítido*, *Suave*, *Puro*) e **AAudio** lock-free com *Audio Master Clock*.

### Gráficos OpenGL ES 3.0 (Otimizado para GPU Mali)
- **Dual-Shader Fast-Path:** shader mínimo em `lowp` puro sem desvios quando filtros estão desligados, e shader completo para **Scanlines**, **Grade LCD**, **Ghosting**, **Correção de Cor LCD** e ajustes de brilho/contraste/saturação.
- **Pipeline TBDR Mali:** descarte de *tile* via `glClear`, configuração enxuta **EGL `8-8-8-0-0-0`** (sem Depth/Stencil/Alpha no Tile Buffer), `TripleVideoBuffer` lock-free e **Escala GPU Mali** (`Auto`, `100%`, `75%`, `50%`).

### Interface, Qualidade de Vida e Personalização
- **Hub de Consoles e Biblioteca:** alternância animada entre **GBA**, **GBC** e **GB**, visualização em **Carrossel** ou **Grade**, busca, **Favoritos**, importação em lote via **Android SAF** (`.gb`, `.gbc`, `.gba` e `.zip`).
- **Metadados e Capas Automáticas:** identificação de jogos pelo código interno da ROM (inclusive traduções/hacks), busca automática de capas (**Libretro Thumbnails**) e informações.
- **Fast Forward até `10x` sem distorcer o áudio:** acelera o jogo em `2x`, `3x`, `4x`, `6x`, `8x` ou `10x` mantendo a música no ritmo e tom normais (`1x`), além de **Slow Motion (`0.5x`)** e **Rewind**.
- **Cheats Salvos por Jogo:** suporte a **GameShark**, **CodeBreaker** e **Action Replay** no GBA e **GameShark / GameGenie** no GB/GBC, com entrada multi-linha persistida por jogo.
- **Controles e Cartão do Jogador:** botões 3D ou estilo **Simples**, suporte a **Gamepad físico**, **Editor de Layout** independente para retrato/paisagem, **55+ configurações** salvas por console e **Cartão do Jogador** personalizável.

---

## Estrutura do Projeto

```text
├── .github/workflows/build-apk.yml            # Build automático do APK via GitHub Actions
├── .gitignore                                 # Regras de exclusão (ROMs/builds locais nunca sobem)
└── android/                                   # Projeto Android Nativo (Kotlin + Compose + C++ NDK)
    ├── build.gradle.kts
    └── app/
        ├── build.gradle.kts
        └── src/main/
            ├── AndroidManifest.xml
            ├── cpp/                           # Núcleos GB/GBC/GBA, Áudio e OpenGL ES 3.0
            │   ├── CMakeLists.txt
            │   ├── gb_core.hpp / gb_core.cpp
            │   ├── gba_core.hpp / gba_core.cpp
            │   ├── audio_engine.hpp / audio_engine.cpp
            │   ├── gl_renderer.hpp / gl_renderer.cpp
            │   ├── triple_video_buffer.hpp
            │   └── jni_bridge.cpp
            ├── java/com/irinelstudio/amethyst/
            │   ├── NativeCore.kt              # Ponte JNI Kotlin <-> C++
            │   ├── Models.kt                  # Persistência, Header Parser e Scraper
            │   ├── GameSurface.kt             # GLSurfaceView, EGL Mali e escala dinâmica
            │   ├── ControlsOverlay.kt         # Controles táteis 3D/Simples e Editor de Layout
            │   ├── HomeScreens.kt             # Hub, Biblioteca, Configurações e Cartão do Jogador
            │   └── MainActivity.kt            # Ciclo de vida, SAF, Saves e Gamepad físico
            └── res/                           # Ícone adaptativo e temas
```

---

## Como Compilar e Instalar no Android

### Via GitHub Actions (Automático)
1. Faça *push* para a branch `main` ou dispare o workflow **`Build Amethyst APK`** na aba **Actions**.
2. Baixe o artefato **`Amethyst-APK`** (`Amethyst-release.apk`) e instale no aparelho (Android 8.0+ / API 26+).

### Compilação Local (Android Studio / Gradle)
```bash
cd android
gradle assembleRelease
```

---

## Licença

Copyright (C) 2026 Irinel Studio.

O Amethyst é software livre: você pode redistribuí-lo e/ou modificá-lo sob os termos da **GNU General Public License versão 3** (GPLv3), publicada pela Free Software Foundation. Veja o arquivo [`LICENSE`](LICENSE).

---

## Créditos e Licenças de Terceiros

- **Filtro xBR:** algoritmo por Hyllian; limiares de cor (hqx) por Maxim Stepin. Implementação própria do Amethyst.
- **Filtro Scale2x:** algoritmo de Andrea Mazzoleni. Implementação própria do Amethyst.
- **Sinopses dos jogos:** obtidas da Wikipédia, sob licença CC BY-SA. O app mostra "Fonte: Wikipédia (CC BY-SA)" junto de cada sinopse.
- **Dados dos jogos:** obtidos do Wikidata, sob licença CC0.
- **Capas dos jogos:** baixadas durante o uso do acervo [libretro-thumbnails](https://github.com/libretro-thumbnails). Nenhuma capa acompanha o app; as artes pertencem aos respectivos donos dos jogos.
- **Bibliotecas AndroidX / Jetpack Compose:** © The Android Open Source Project, licença Apache 2.0.

"Game Boy", "Game Boy Color", "Game Boy Advance" e "Nintendo" são marcas registradas da Nintendo, citadas apenas para identificar a plataforma compatível.

---

## Aviso Legal

Este repositório contém **apenas o código-fonte original do emulador** (*clean-room*). Nenhuma ROM comercial ou arquivo de BIOS proprietário acompanha o projeto. Utilize apenas jogos *homebrew* ou backups de sua própria posse legal.
