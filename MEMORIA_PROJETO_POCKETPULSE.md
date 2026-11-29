# Memória do Projeto — PocketPulse (Emulador Web / Futuro APK Android)

> Use este arquivo junto com `Emulador de Game Boy.html` para continuar o desenvolvimento em qualquer outra IA sem perder contexto, arquitetura, otimizações ou regras de design.

---

## 1. Visão Geral e Arquivos do Projeto
- **Arquivo principal (single-file):** `Emulador de Game Boy.html` (HTML + CSS + JS + WebGL2 + WebAudio + IndexedDB em um único arquivo autossuficiente).
- **Objetivo do usuário:** Emulador retrô completo para celular (otimizado para rodar liso até em aparelhos fracos / **GPU Mali**), com plano futuro de empacotamento em **APK Android** (via Capacitor, Cordova ou Android WebView) e expansão para múltiplos consoles (`SYS` / `CORES`).
- **Identidade visual:** **PocketPulse** (ícone SVG de portátil com pulso + `Pocket` branco + `Pulse` em `Pixelify Sans` com gradiente animado `hueFlow`).

---

## 2. Arquitetura Técnica e Otimizações Aplicadas

### A. Núcleo de Emulação GB / GBC (`LR35902` + PPU + APU)
- **CPU (`step`, `cb`, `alu`, `f8`)**:
  - `f8()` faz *fetch* inline direto de `rom[]` quando `pc < 0x8000` (sem passar por `rd()`/`rb()`).
  - *Offsets* pré-calculados na troca de banco (`setBank()`, `wb()`): `bankOff`, `vbkOff`, `rabOff`, `sbOff` — evitando multiplicações e módulos nos acessos de memória.
  - `romMask` para usar `& romMask` quando o tamanho da ROM é potência de 2.
  - Suporte a ROM pura, **MBC1**, **MBC3** e **MBC5**; SRAM persistida em `localStorage` com flag `eramDirty` e leitura em blocos de 8 KB.
  - *Double Speed* do CGB (`0xFF4D` + `STOP`, `dbl`), HDMA/GDMA (`0xFF51`–`0xFF55`) e DMA OAM (`0xFF46`).
- **PPU (`lineDMG`, `lineCGB`, `adv`)**:
  - **Caminhos separados** (`lineDMG(y)` e `lineCGB(y)`) para eliminar checagens `cgb ? ... : ...` dentro dos loops de 160 pixels e sprites.
  - **Cache de tile** por scanline (`lastK`): lê `vram[mi]`, atributos e bytes de tile apenas quando muda de tile (reduz ~8× as leituras de VRAM).
  - **Cache de paleta CGB** (`bgc` / `obc` em `Uint32Array(32)`): atualizado apenas na escrita em `0xFF69`/`0xFF6B`, `reset()` e `unsnap()`.
  - Lista de sprites pré-alocada (`oamL = new Uint8Array(10)`) com *insertion sort* in-place no DMG.
  - **Frameskip (`skipR`)**: pula `lineDMG`/`lineCGB` e `draw()` em quadros intermediários no modo Turbo (`ff`) e quando `S.fs` (pular quadros) está ativo, incluindo **auto-frameskip (`autoSkp`)** se um quadro passar de `13 ms`.
- **APU (`audio`, `setAR`, `gen`, `seq`)**:
  - **Ring Buffer Zero-GC** (`AB = 8192`, `abL`, `abR` em `Float32Array`) ligado a `ScriptProcessorNode` (funciona tanto em `http://` quanto em `file://` / WebView Android).
  - **Anti-chiado no modo CGB:** em *underrun*, aplica decaimento suave (`* 0.96`) a partir da última amostra em vez de zerar bruscamente; margem de *jitter* aumentada (`av > 6144`); filtro Nyquist (`inc < 0.5`) silenciando frequências ultrassônicas; divisões de taxa pré-calculadas (`invS1`, `invS2`, `invS3`).
  - Modo econômico (`S.aq = 0`) gera metade das amostras e duplica no buffer.

### B. Renderizador WebGL2 (Otimizado para GPU Mali)
- **Contexto WebGL2** (`alpha: false, antialias: false, depth: false, stencil: false, powerPreference: 'low-power', desynchronized: true`) + fallback Canvas 2D com `ImageData` pré-alocado (`img2`).
- Textura imutável (`gl.texStorage2D` `RGBA8`) com `TEXTURE_BASE_LEVEL = 0` e `TEXTURE_MAX_LEVEL = 0`, 1 triângulo *fullscreen*, e *fast-path* no fragment shader quando `S.fx == 0` (sem scanlines/grade).
- Estados fixos não utilizados desabilitados (`BLEND`, `DEPTH_TEST`, `CULL_FACE`, `SCISSOR_TEST`, `STENCIL_TEST`), `v` em `mediump`, e sem `box-shadow` no `<canvas>`.
- Escala DPR em `fitCanvas()` limitada a `min(dpr, 1.5) * [0.5, 0.85, 1.15][S.rq]`.

### C. Controles 3D, D-pad e Editor de Layout
- **D-pad 3D sem `filter: drop-shadow`:** camadas puras (`.dpw` cavidade + `.dps` extrusão + `.dpc` cruz animada apenas com `transform` / `will-change: transform`), garantindo 60 FPS na Mali sem *offscreen render targets*.
- **Botões `A`/`B`/`Select`/`Start` 3D** com resposta tátil (`navigator.vibrate`) + suporte a **Gamepad API** (`pollGP`) e teclado (`Setas`, `Z`, `X`, `Enter`, `Shift`, `Esc`).
- **Editor de Layout da Tela (`startEdit`, `applyLayout`, `S.lay`)**:
  - Acessível em `⚙ Configurações → Controles → Editar layout da tela`.
  - Permite mover (arrastar) e redimensionar (`0.5×`–`1.8×`) individualmente: **Tela do jogo (`c`)**, **D-Pad (`dp`)**, **Botão A (`a`)**, **Botão B (`b`)**, **Select/Start (`ss`)**, **Turbo (`ffb`)** e **Menu (`mb`)**.
  - Funciona em paisagem e retrato (`.dev` rotacionado 90°) e salva em `localStorage` (`gbc:set`).

---

## 3. Interface Inicial (Estilo Daijishō), Biblioteca, Scraper e Perfil

### A. Fluxo da Tela Inicial (`.home`)
1. **Entrada no Hub de Consoles (`hubMode = 1`, `#hub`)**:
   - Já abre exibindo os cards de consoles (**Game Boy Color** e **Game Boy**, mais outros sistemas com ROMs), com ilustração SVG animada do aparelho, contagem de jogos e botão `Abrir →`.
   - Clicar em um console entra na biblioteca filtrada daquele sistema (botão `‹ Consoles` volta ao Hub).
2. **Biblioteca de Jogos (`#chips`, `#libbar`, `#info`, `#car`)**:
   - Alternância animada entre **Carrossel** e **⊞ Grade** (`#vmod`).
   - Barra `#libbar`: busca em tempo real (`#q`), filtro **`★ Favoritos`** (`#favf`) e ordenação **`⇅ Recentes / A–Z / Mais jogados / Nota`** (`#ord`).
   - Painel `#info`: badges do sistema e nota (`★`), título, sinopse (`#idsc`), ano/tempo/tamanho, capa em destaque (`#hcov`), botões **`Jogar`**, **`☆ Favoritar`**, **`↻ Capa/Info`** e **`Apagar`**.
   - Layout flexível responsivo testado em `1280×720`, `640×360` e `360×800` sem sobreposição entre botões e carrossel.

### B. Adição de ROMs, Renomeação Original e Scraper
- **Onde adicionar:** dentro de **`⚙ Configurações → Sistema`**:
  - **`📁 Adicionar pasta de ROMs`** (`#fd` com `webkitdirectory`)
  - **`+ Adicionar arquivo ROM`** (`#f` com `multiple`)
- **Renomeação automática (`origTitle`)**: lê o título interno do header do cartucho (`0x134`–`0x143`) e converte abreviações pelo mapa `HD_MAP` (ex.: `POKEMON RED` → `Pokemon - Red Version`) para garantir busca exata de capa/metadados.
- **Scraper (`scrapeGame`)**:
  1. Busca boxart oficial em `raw.githubusercontent.com/libretro-thumbnails/{Nintendo_-_Game_Boy|Nintendo_-_Game_Boy_Color}/master/Named_Boxarts/...png` (com `url("${cv_}")` entre aspas no CSS).
  2. Consulta Wikipédia (`en` / `pt` com `origin=*`, filtrando artigos de consoles/personagens) e Wikidata (`P577` ano, `P444` nota).
  3. Salva tudo no `IndexedDB` (`gbc`, stores `roms` e `states`).

### C. Configurações Completas & Perfil Retrô (Trainer Card)
- **Configurações (`#cfg` / `#mb`)**: acessíveis antes e durante o jogo; fecham ao clicar fora do pop-up `.pn` ou pressionar `Esc`; animações suaves de abertura e troca de abas.
  - Abas: `Jogo` (em partida), `Controles`, `Vídeo` (inclui Paleta GB, Frameskip, Turbo), `Áudio` (Volume, Qualidade 22kHz/Padrão, Buffer), `Sistema` (Adicionar pasta/ROM, Modelo GB, Auto-save, Mostrar FPS, Tema, Limpar states, Restaurar padrões).
- **Perfil Retrô (`#profb`, `#tcard`)**:
  - Foto de perfil personalizável (upload cortado para `160×160` WebP ou 4 avatares SVG pixelados), nome editável, ID `#PP-XXXX`, Nível (`LV.1`–`99`) e Rank.
  - **Jogo favorito automático** (maior tempo jogado), **6 insígnias desbloqueáveis**, **tabela de uso** com barras de porcentagem e botão **`📥 Baixar Card PNG`**.

---

## 4. Chaves de Armazenamento Local
- `IndexedDB` (`gbc` v2): stores `roms` (ROMs, capas, sinopse, nota, ano, `played`, `fav`) e `states` (save states).
- `localStorage`:
  - `gbc:set`: configurações (`S`, incluindo `S.lay` do editor de layout).
  - `gbc:prof`: dados do perfil (`PROF`: `name`, `id`, `av`, `photo`).
  - `gb:<header>`: SRAM de cada jogo.

---

## 5. Próximos Passos Planejados
1. **Empacotamento em APK Android** (ex.: Capacitor / Android WebView, garantindo suporte ao seletor de arquivos/pasta no Android e controle de botão Voltar).
2. **Novos núcleos de consoles** registrados em `CORES` e ativados com `ok: 1` em `SYS` (NES, Master System / Game Gear, GBA, SNES, etc.).
