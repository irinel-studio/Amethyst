# Amethyst — guia para o Claude

Emulador Android nativo de GB, GBC e GBA. Kotlin + Jetpack Compose na interface, C++17 (NDK) nos núcleos, AAudio no som, OpenGL ES 3.0 no vídeo. Pacote `com.irinelstudio.amethyst`. Respondo ao Irinel em português, em frases curtas.

## Como economizar tokens

- Os arquivos são grandes (veja o mapa abaixo). **Nunca leia um arquivo inteiro.** Ache o trecho com `grep -n "fun Nome"` e leia só a faixa de linhas (`sed -n 'a,bp'` ou o Read com offset e limit).
- Os números de linha mudam. Use os nomes de função como âncora, não as linhas.
- Mexeu só na interface? Não abra `cpp/`. Mexeu só no núcleo? Não abra os `.kt` além de `NativeCore.kt`.
- Não leia o README para entender o código. A estrutura está aqui.

## Onde mexer em cada coisa

Pasta base Kotlin: `android/app/src/main/java/com/irinelstudio/amethyst/`. Pasta base C++: `android/app/src/main/cpp/`.

| Quero mexer em... | Arquivo | Âncora |
|---|---|---|
| D-pad | `ControlsOverlay.kt` | `Dpad3D` |
| Botões A/B | `ControlsOverlay.kt` | `ActionButton3D` |
| Ombros L/R | `ControlsOverlay.kt` | `ShoulderButton3D` |
| SELECT/START | `ControlsOverlay.kt` | `PillButton3D` |
| Ícones do topo (P1, QS, QL, AF...) | `ControlsOverlay.kt` | `TopIconButton3D` |
| Visual 3D compartilhado dos botões | `ControlsOverlay.kt` | `Raised3D` |
| Posição dos controles e editor de layout | `ControlsOverlay.kt` | `ControlsAndEditorOverlay`, `edMod`, `layOf` |
| Tela inicial, hub, biblioteca, capas | `HomeScreens.kt` | `AmethystHomeScreen`, `ConsoleHubView`, `GameCard`, `rememberDiskBitmap` |
| Menu de configurações | `HomeScreens.kt` | `SettingsModal` e os `Set*` (`SetSwitchRow`, `SetSliderPref`...) |
| Trainer Card / perfil | `HomeScreens.kt` | `ProfileModal`, `PixelAvatarCanvas` |
| Novas configurações salvas | `Models.kt` | `AppSettings` (e `AmethystStorage` para gravar) |
| Dados de jogo, saves, biblioteca em disco | `Models.kt` | `AmethystStorage`, `GameMeta` |
| Leitura do cabeçalho da ROM | `Models.kt` | `RomHeader` |
| Busca de capas e metadados | `Models.kt` | `MetadataScraper` |
| Ciclo de vida, importar ROM (SAF), saves, gamepad físico | `MainActivity.kt` | classe `MainActivity`, `dispatchKeyEvent` |
| Tela do jogo, escala Mali, rewind | `GameSurface.kt` | `GameGlSurface`, `AmethystRenderer`, `RewindBuffer` |
| Ponte Kotlin para C++ | `NativeCore.kt` + `cpp/jni_bridge.cpp` | funções `Java_..._NativeCore_*` |
| Núcleo GB/GBC (CPU, PPU, APU, MBC) | `cpp/gb_core.cpp/.hpp` | — |
| Núcleo GBA | `cpp/gba_core.cpp/.hpp` | — |
| Som | `cpp/audio_engine.cpp/.hpp` | — |
| Vídeo OpenGL (shaders, filtros) | `cpp/gl_renderer.cpp/.hpp` | — |
| Buffer de vídeo entre threads | `cpp/triple_video_buffer.hpp` | — |
| Build nativo | `cpp/CMakeLists.txt` | — |
| Versão, SDK, dependências | `android/app/build.gradle.kts` | — |
| Build automático e Release | `.github/workflows/build-apk.yml` | — |

Tamanho aproximado, para decidir como ler: `gba_core.cpp` 2700 linhas, `HomeScreens.kt` 2200, `MainActivity.kt` 1350, `gb_core.cpp` 1300, `Models.kt` 1300, `ControlsOverlay.kt` 1000, `jni_bridge.cpp` 570.

## Convenções

- Todos os botões 3D usam a mesma superfície `Raised3D` (poço escuro, borda roxa, lateral extrudada, tampa roxa com brilho). Para mudar o visual de todos, mexa nela. Cores principais: tampa `9A76DC → 6A46AC → 583A94`, borda `4B3A7C → 2A1F47`, texto escuro `23183A`.
- Cada botão tem um modo `simpleStyle` (estilo plano). Ao mudar um botão, mantenha esse modo funcionando.
- O D-pad (`Dpad3D`) desenha em Canvas. A detecção do toque é separada do desenho: não misture.
- Nova configuração: campo em `AppSettings` (`Models.kt`), gravação em `AmethystStorage`, controle na `SettingsModal` (`HomeScreens.kt`).
- Nova função nativa: declarar em `NativeCore.kt` e implementar como `Java_com_irinelstudio_amethyst_NativeCore_*` em `jni_bridge.cpp`. Os dois lados precisam bater.

## Compilar e testar

- Requisitos: JDK 17, Android SDK (API 35) e Gradle 8.9. **Não há `gradlew` no repositório**: use o `gradle` instalado.
- No Windows do Irinel o SDK fica em `%LOCALAPPDATA%\Android\Sdk`, mas `ANDROID_HOME` e `android/local.properties` podem faltar. Se o build reclamar do SDK, aponte `sdk.dir` ou defina `ANDROID_HOME`.
- Rodar a partir de `android/`:
  - `gradle assembleDebug` — build de debug.
  - `gradle lint` — deve passar com 0 erros.
  - `gradle assembleRelease` — release (assinatura via variáveis `AMETHYST_KEYSTORE*`, opcional).
- Minha nuvem **não tem o Android SDK**: lá só dá para editar código. Compilar e testar de verdade é no PC do Irinel (emulador `AmethystTest`).
- Emulador de teste `AmethystTest` (AVD): a GPU de hardware travou, então ele roda em modo GPU por software, sem janela, e a tela é 640x320. O app instalado ali precisa ter a mesma assinatura da build de debug; se a instalação falhar por assinatura, desinstale a versão antiga (guarde um backup dos dados antes).
- Lint: sem as correções do PR de lint (`lint-fixes`), o lint acusa 4 erros conhecidos, todos falsos positivos (`RestrictedApi` em `dispatchKeyEvent` e `ProduceStateDoesNotAssignValue` em `rememberDiskBitmap`).
- O workflow roda no push para `main` e publica `Amethyst-release.apk` e `Amethyst-debug.apk` como artefatos e Release.

## Regras

- **Nunca** colocar ROMs, BIOS, saves ou APKs no repositório. O `.gitignore` bloqueia `Roms/`, `.gb`, `.gbc`, `.gba`, `.nes`, `.sfc`, `.smc`, `.zip` e `.apk`. Não bloqueia `.nds`, saves nem `android/app/.cxx/` (pasta de build nativo): não use `git add .`, adicione só os arquivos que você mudou.
- No PC do Irinel, só mexer dentro da pasta aprovada (`Documents\Amethist`) e do emulador. Não procurar nem copiar ROMs ou documentos de outras pastas sem pedir. Para testes, usar só o que ele colocar lá ou pedir por escrito.
- Não apagar nada por conta própria (arquivos, branches, releases).
- Não fazer merge de PR sem ordem do Irinel.
- No PC do Irinel o modo automático de permissões barra `git push` se o pedido não for explícito. A sessão da nuvem publica o código; o PC só compila e testa.
- Commits e PRs seguem o padrão do projeto, com a atribuição pedida na sessão.
