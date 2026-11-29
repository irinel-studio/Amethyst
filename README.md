# Amethyst

Emulador portátil leve para **Game Boy** e **Game Boy Color** focado em desempenho em dispositivos móveis (incluindo GPUs Mali), com interface inspirada no Daijishō, controles 3D personalizáveis e build automático para **Android APK** (~657 KB).

---

## Principais Recursos

- **Núcleo GB / GBC otimizado:**
  - CPU LR35902 com *fetch* inline de ROM, *offsets* pré-calculados de bancos e suporte a ROM pura, **MBC1**, **MBC3** e **MBC5**.
  - Suporte a modo *Double Speed* do Game Boy Color (`0xFF4D`), HDMA/GDMA e OAM DMA.
  - PPU com caminhos separados (`lineDMG` / `lineCGB`), cache de *tiles* por scanline, cache de paletas CGB e *frameskip* automático.
  - APU com *ring buffer* circular sem alocações (`Float32Array`), suavização anti-chiado no modo CGB, filtro Nyquist e sincronização adaptativa de áudio.
- **Renderizador WebGL2 para GPUs Mali:**
  - Textura imutável `RGBA8` em 1 *draw call*, *fast-path* no shader sem efeitos, escala de DPR configurável e fallback Canvas 2D.
  - Efeitos opcionais de Scanlines, Grade LCD, Filtro Pixelado/Suave e 4 paletas clássicas de DMG.
- **Interface inspirada no Daijishō:**
  - Hub inicial de consoles com seleção entre **Game Boy Color** e **Game Boy** e ilustrações animadas.
  - Biblioteca com visualização em **Carrossel** ou **Grade**, busca em tempo real, **Favoritos**, ordenação (*Recentes*, *A–Z*, *Mais jogados*, *Nota*) e importação em lote de arquivos ou pastas.
  - Renomeação automática pelo título interno do header da ROM e busca automática de capa oficial, sinopse, ano e nota.
- **Controles 3D, Editor de Layout e Perfil:**
  - D-pad 3D animado via `transform` puro na GPU, botões táteis 3D, suporte a **teclado** e **Gamepad API** (controles Bluetooth/USB).
  - **Editor de Layout da Tela** para mover e redimensionar individualmente a tela e cada botão (em paisagem e retrato).
  - **Trainer Card (Perfil Retrô)** com foto personalizada ou avatares em pixel art, nível, insígnias, jogo favorito por tempo de jogo, tabela de uso e exportação em PNG.
  - **Save States**, SRAM em `IndexedDB`, *WakeLock* para manter a tela acesa e avanço rápido (`2x`/`3x`/`4x`).

---

## Estrutura do Projeto

```text
├── PocketPulse.html                  # Núcleo completo do emulador e interface web
├── CONTEXT.md                        # Documentação técnica e guia de continuidade
├── android/                          # App wrapper Android em Kotlin (WebView puro)
│   └── app/src/main/
│       ├── java/com/irinelstudio/amethyst/MainActivity.kt
│       ├── AndroidManifest.xml
│       └── res/
└── .github/workflows/build-apk.yml   # Compilação automática do APK via GitHub Actions
```

---

## Como Executar

### No navegador (PC ou celular)
Abra [PocketPulse.html](PocketPulse.html) localmente via servidor HTTP (por exemplo, `python -m http.server`) ou diretamente no navegador e adicione suas ROMs em **⚙ Configurações → Sistema**.

### Como APK no Android
1. Faça *push* para a branch `main` ou dispare o workflow manualmente na aba **Actions** (`Build Amethyst APK`).
2. Ao final do build, baixe o artefato **`Amethyst-APK`** (`Amethyst-release.apk`) e instale no aparelho.

---

## Aviso Legal

Este repositório contém **apenas o código do emulador**. Nenhuma ROM comercial ou arquivo de BIOS proprietário acompanha o projeto. Utilize apenas jogos *homebrew* ou backups de sua própria posse legal.
