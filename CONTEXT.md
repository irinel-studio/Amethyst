# Contexto Técnico — Amethyst

> Documento de referência para dar continuidade ao desenvolvimento do **Amethyst** em qualquer ambiente ou assistente de IA sem perda de contexto técnico.

---

## 1. Visão Geral e Arquivos
- **Núcleo Web (`PocketPulse.html`):** aplicação *single-file* (HTML + CSS + JS + WebGL2 + Web Audio + IndexedDB).
- **Wrapper Android (`android/`):** projeto Android nativo enxuto em **Kotlin WebView puro** (`com.irinelstudio.amethyst`), sem frameworks externos, compilando para um APK de ~657 KB (`Amethyst-release.apk`).
- **Build na nuvem (`.github/workflows/build-apk.yml`):** copia `PocketPulse.html` para `android/app/src/main/assets/index.html` e compila `assembleRelease` automaticamente no GitHub Actions.
- **Privacidade/Legal (`.gitignore`):** `Roms/`, `*.gb`, `*.gbc`, `*.apk` e artefatos de build são ignorados para nunca versionar ROMs comerciais.

---

## 2. Arquitetura do Emulador (`PocketPulse.html`)

### A. CPU, Memória e Mappers (`LR35902`)
- **`f8()`:** *fetch* inline direto de `rom[]` quando `pc < 0x8000` (sem passar por `rd()`/`rb()`).
- **Offsets pré-calculados:** `setBank()` e `wb()` atualizam `bankOff`, `vbkOff`, `rabOff` e `sbOff` na troca de banco, trocando multiplicações por bitmasks (`|`).
- **`romMask`:** aplica `& romMask` quando o tamanho da ROM é potência de 2.
- **Mappers:** ROM pura, **MBC1**, **MBC3** e **MBC5**; CGB *Double Speed* (`0xFF4D` + `STOP`), OAM DMA (`0xFF46`) e HDMA/GDMA (`0xFF51`–`0xFF55`).

### B. PPU (`lineDMG`, `lineCGB`, `adv`)
- **Caminhos dedicados:** `lineDMG(y)` e `lineCGB(y)` separados para eliminar checagens `cgb ? ... : ...` dentro dos loops de 160 pixels e sprites.
- **Cache de tile por scanline (`lastK`):** lê tile, atributos e bitplanes apenas uma vez a cada 8 pixels.
- **Cache de paleta CGB:** `bgc` e `obc` (`Uint32Array(32)`) atualizados somente na escrita em `0xFF69`/`0xFF6B`, `reset()` e `unsnap()`.
- **Sprites:** buffer pré-alocado `oamL = new Uint8Array(10)` com *insertion sort* in-place no DMG.
- **Frameskip (`skipR`, `autoSkp`):** pula `lineDMG`/`lineCGB` e `draw()` em quadros intermediários de avanço rápido (`ff`) ou quando um quadro excede `13 ms` no modo `Pular quadros: Auto`.

### C. APU (`audio`, `setAR`, `gen`, `seq`)
- **Ring Buffer Zero-GC:** `abL` / `abR` (`Float32Array(8192)`) alimentando `ScriptProcessorNode` (compatível com `file://`, `http://` e Android WebView).
- **Anti-chiado CGB:** em *underrun*, decaimento suave (`* 0.96`) a partir da última amostra; margem de *jitter* até `6144` amostras; silenciamento de frequências acima de Nyquist (`inc >= 0.5`); divisão por taxa pré-calculada em `invS1`, `invS2` e `invS3`.
- **Sincronização dinâmica de clock:** `frame()` ajusta `CPS` levemente (`±0.6%`) conforme o nível de preenchimento do *ring buffer* para evitar *drift* entre vídeo e áudio.

### D. Renderização WebGL2 (Otimizado para GPU Mali)
- Contexto com `alpha: false, antialias: false, depth: false, stencil: false, powerPreference: 'low-power', desynchronized: true` + fallback Canvas 2D com `ImageData` pré-alocado (`img2`).
- Textura imutável `RGBA8` (`TEXTURE_BASE_LEVEL = 0`, `TEXTURE_MAX_LEVEL = 0`), *fast-path* no fragment shader quando `S.fx == 0`, estados fixos desnecessários desabilitados e tratamento de `webglcontextlost` (`glLost`).
- DPR limitado em `fitCanvas()` (`min(dpr, 1.5) * [0.5, 0.85, 1.15][S.rq]`).

---

## 3. Interface, Controles, Persistência e Ponte Android

### A. Hub, Biblioteca, Scraper e Perfil
- **Entrada no Hub (`hubMode = 1`, `#hub`):** escolha inicial entre **Game Boy Color** e **Game Boy** com ilustrações SVG animadas.
- **Biblioteca (`#chips`, `#libbar`, `#info`, `#car`):** alternância animada **Carrossel ↔ Grade** (`#vmod`), busca (`#q`), favoritos (`#fav`, `#favf`), ordenação (`#ord`).
- **Importação e Renomeação (`origTitle`, `addFiles`):** acessada por **`⚙ Configurações → Sistema`** (`📁 Adicionar pasta de ROMs` / `+ Adicionar arquivo ROM`), renomeia pelo header interno (`0x134`–`0x143` + `HD_MAP`) e busca capa oficial (Libretro Thumbnails via `raw.githubusercontent.com`), descrição, ano e nota (Wikipédia + Wikidata).
- **Perfil (`#profb`, `#tcard`):** Trainer Card retrô com upload de foto (`160×160` WebP) ou 4 avatares SVG, nível, 6 insígnias, jogo favorito por tempo de jogo, tabela de uso e download em PNG.

### B. Controles 3D e Editor de Layout
- **D-pad 3D sem `filter: drop-shadow`:** camadas puras (`.dpw`, `.dps`, `.dpc`) com animação exclusiva em `transform`.
- **Editor de Layout (`startEdit`, `S.lay`):** move e redimensiona cada botão e a tela do jogo (`0.5×`–`1.8×`), com suporte à rotação retrato.
- **Ponte Android (`window.__amethystBack`):** integrada ao `OnBackPressedCallback` do `MainActivity.kt` para fechar modais, pausar ou voltar ao Hub com o botão Voltar físico.

### C. Armazenamento Local
- **`IndexedDB` (`gbc` v3):**
  - `roms`: metadados, capa, sinopse, nota, ano, `played`, `fav`.
  - `blobs`: binários das ROMs carregados sob demanda em `launch()`.
  - `states`: *save states* (`snap()` / `unsnap()`).
  - `sram`: saves de cartucho (com migração automática `migrate()` e fallback `localStorage`).
- **`localStorage`:** `gbc:set` (configurações + `S.lay`), `gbc:prof` (perfil do jogador).

---

## 4. Próximos Passos Planejados
1. **Armazenamento Nativo SAF no Android:** expor ponte Kotlin `@JavascriptInterface` para ler pastas persistentes do Android sem copiar ROMs manualmente toda vez.
2. **Novos núcleos de consoles:** implementar e registrar novos sistemas em `CORES` / `SYS` (NES, Master System / Game Gear, GBA, SNES), avaliando núcleos em **WebAssembly (`.wasm`)** para os consoles mais pesados.
3. **Assinatura de release:** configurar *keystore* própria no GitHub Secrets caso queira publicar o APK na Play Store.
