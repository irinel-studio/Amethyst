// Menu de Ajustes e de pausa da versão de PC, com o mesmo desenho do SettingsModal do Android
// (trilho lateral com abas numeradas, seções em cartões). Só mostra as opções que existem no PC.
package com.irinelstudio.amethyst

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.irinelstudio.amethyst.desktop.AppDirs
import com.irinelstudio.amethyst.desktop.AppState
import com.irinelstudio.amethyst.desktop.Bindings
import com.irinelstudio.amethyst.desktop.NativeCore
import com.irinelstudio.amethyst.desktop.chooseFolder
import com.irinelstudio.amethyst.desktop.chooseRomFile
import com.irinelstudio.amethyst.desktop.chooseSaveFile
import com.irinelstudio.amethyst.desktop.chooseZipFile
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlin.math.roundToInt

private val filterNames = listOf("Pixelado", "Suave", "Nítido", "Scale2x", "xBR 2x", "xBR 4x")

@Composable
fun DesktopSettingsModal(
    app: AppState,
    inGame: Boolean,
    fpsText: String,
    toggleFullscreen: () -> Unit,
    onClose: () -> Unit
) {
    val s = app.settings
    @Suppress("UNUSED_VARIABLE") val version = app.settingsVersion // redesenha quando algo muda
    val tabs = if (inGame) listOf("Jogo", "Controles", "Vídeo", "Áudio", "Sistema") else listOf("Controles", "Vídeo", "Áudio", "Sistema")
    var tab by remember(inGame) { mutableStateOf(tabs.first()) }
    var slotRefresh by remember { mutableIntStateOf(0) }
    val game = app.activeGame

    BoxWithConstraints(
        modifier = Modifier
            .fillMaxSize()
            .background(Color(0xD9050309).t())
            .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null, onClick = onClose),
        contentAlignment = Alignment.Center
    ) {
        val panelW = if (maxWidth > 1080.dp) 1020.dp else maxWidth * 0.95f
        val panelShape = RoundedCornerShape(22.dp)
        Row(
            modifier = Modifier
                .width(panelW)
                .fillMaxHeight(0.9f)
                .shadow(24.dp, panelShape, ambientColor = Amy.Accent, spotColor = Amy.Accent)
                .clip(panelShape)
                .background(Amy.Panel)
                .border(1.dp, Amy.Stroke, panelShape)
                .clickable(interactionSource = remember { MutableInteractionSource() }, indication = null, onClick = {})
        ) {
            // Trilho lateral: título, abas e botão de retomar/fechar
            Column(
                modifier = Modifier
                    .width(210.dp)
                    .fillMaxHeight()
                    .background(Amy.Bg)
                    .padding(start = 14.dp, end = 12.dp, top = 16.dp, bottom = 14.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                    AmethystGemIcon(Modifier.size(16.dp))
                    AmyLabel(if (inGame) "Pausado" else "Ajustes", Amy.AccentHi)
                }
                Text(
                    if (inGame) (game?.title ?: "Jogo em execução") else "Configurações",
                    color = Amy.Text, fontSize = 15.sp, fontWeight = FontWeight.ExtraBold, maxLines = 2, overflow = TextOverflow.Ellipsis
                )
                if (inGame) {
                    Text(
                        listOfNotNull(game?.let { formatPlaytime(it.playedMs) }, fpsText.ifBlank { null }).joinToString(" · "),
                        color = Amy.TextDim, fontSize = 10.sp, fontFamily = FontFamily.Monospace
                    )
                }
                Spacer(Modifier.height(8.dp))
                Column(
                    modifier = Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState()),
                    verticalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    tabs.forEachIndexed { i, t -> SettingsTabItem(i + 1, t, tab == t, Amy.Accent) { tab = t } }
                }
                if (inGame) {
                    AmyButton("Biblioteca", Modifier.fillMaxWidth(), kind = AmyButtonKind.Ghost, glyph = Glyph.Back) { app.backToLibrary() }
                    Spacer(Modifier.height(2.dp))
                }
                AmyButton(
                    if (inGame) "Retomar" else "Fechar",
                    Modifier.fillMaxWidth(),
                    kind = if (inGame) AmyButtonKind.Primary else AmyButtonKind.Secondary,
                    glyph = if (inGame) Glyph.Play else Glyph.Close,
                    onClick = onClose
                )
            }
            Box(Modifier.width(1.dp).fillMaxHeight().background(Amy.Stroke))

            AnimatedContent(
                targetState = tab,
                transitionSpec = {
                    (fadeIn(tween(220)) + slideInVertically(tween(260, easing = FastOutSlowInEasing)) { it / 18 }) togetherWith fadeOut(tween(120))
                },
                label = "settingsTab",
                modifier = Modifier.weight(1f).fillMaxHeight()
            ) { curTab ->
                Column(
                    modifier = Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 22.dp, vertical = 18.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Text(curTab, color = Amy.Text, fontSize = 20.sp, fontWeight = FontWeight.ExtraBold)
                    when (curTab) {
                        "Jogo" -> {
                            SetSectionHeader("ESTADOS SALVOS")
                            SetSectionCard {
                                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth().padding(12.dp)) {
                                    for (slot in 0..3) {
                                        val f = remember(game?.id, slotRefresh) { if (game != null) app.emu.stateFile(slot) else null }
                                        val has = f?.isFile == true
                                        val sel = app.stateSlot == slot
                                        Column(
                                            modifier = Modifier
                                                .weight(1f)
                                                .clip(RoundedCornerShape(8.dp))
                                                .background(if (sel) Color(0xFF2C2640).t() else Color(0xFF13121A).t())
                                                .border(1.dp, if (sel) Color(0xFF9A78E6).t() else Color(0xFF2A2736).t(), RoundedCornerShape(8.dp))
                                                .clickable { app.stateSlot = slot }
                                                .padding(8.dp),
                                            horizontalAlignment = Alignment.CenterHorizontally,
                                            verticalArrangement = Arrangement.spacedBy(4.dp)
                                        ) {
                                            Box(
                                                Modifier.fillMaxWidth().height(46.dp).clip(RoundedCornerShape(4.dp)).background(Color(0xFF0B0A10).t()),
                                                contentAlignment = Alignment.Center
                                            ) {
                                                Text(
                                                    if (has) SimpleDateFormat("dd/MM HH:mm", Locale.getDefault()).format(Date(f!!.lastModified())) else "Vazio",
                                                    color = if (has) Amy.AccentHi else Color(0xFF7D7990).t(), fontSize = 10.sp
                                                )
                                            }
                                            Text("Slot ${slot + 1}", color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.Medium)
                                        }
                                    }
                                }
                                SetDivider()
                                Row(horizontalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.fillMaxWidth().padding(12.dp)) {
                                    SetActionBtn("Salvar no Slot ${app.stateSlot + 1}  (F5)", Modifier.weight(1f)) { app.saveState(); slotRefresh++ }
                                    SetActionBtn("Carregar Slot ${app.stateSlot + 1}  (F8)", Modifier.weight(1f)) { app.loadState(); onClose() }
                                }
                            }

                            SetSectionHeader("AÇÕES RÁPIDAS")
                            SetSectionCard {
                                SetSwitchRow("Som ativado", "Mudo rápido", !s.mute) { s.mute = !it; app.changed() }
                                if (s.rewind) {
                                    SetDivider()
                                    SetPrefButton("Voltar no tempo", "Retorna alguns segundos (ou segure ${Bindings.keyName(s.keys["rewind"])} no jogo)") {
                                        NativeCore.rewindStep(); app.showToast("Voltou no tempo")
                                    }
                                }
                                if (app.emu.system == "gb" || app.emu.system == "gbc") {
                                    SetDivider()
                                    SetPrefButton("Alternar paleta DMG", "Troca o esquema de cores do Game Boy clássico") {
                                        s.dmgPalette = (s.dmgPalette + 1) % 4; app.changed()
                                    }
                                }
                                SetDivider()
                                SetPrefButton("Reiniciar o jogo", "Mesmo que desligar e ligar o console (F2)") { app.emu.reset(); app.showToast("Jogo reiniciado"); onClose() }
                                SetDivider()
                                SetPrefButton("Voltar à biblioteca", "Salva o jogo e fecha") { app.backToLibrary() }
                            }

                            SetSectionHeader("CARTUCHO E SESSÃO")
                            SetSectionCard {
                                val info = remember(game?.id) { runCatching { NativeCore.getCartInfo() }.getOrNull() ?: IntArray(5) }
                                val model = when (info.getOrNull(2)) { 8 -> "SG-1000"; 6 -> "Game Gear"; 5 -> "Master System"; 4 -> "SNES"; 2 -> "GBA"; 1 -> "CGB"; else -> "DMG" }
                                SetCreditRow("Console", "$model · ROM de ${(info.getOrNull(3) ?: 0) / 1024} KB · save de ${(info.getOrNull(4) ?: 0) / 1024} KB")
                                SetDivider()
                                SetCreditRow("Relógio (RTC)", if ((info.getOrNull(1) ?: 0) == 1) "Sim" else "Não")
                                SetDivider()
                                SetCreditRow("Arquivo", game?.path ?: "")
                            }
                        }

                        "Controles" -> {
                            SetSectionHeader("TECLADO")
                            SetSectionCard {
                                Bindings.actions.forEachIndexed { i, a ->
                                    if (i > 0) SetDivider()
                                    val waiting = app.capturing == a.id
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .background(if (waiting) Amy.AccentDeep.copy(alpha = 0.5f) else Color.Transparent)
                                            .clickable { app.capturing = if (waiting) null else a.id }
                                            .padding(horizontal = 14.dp, vertical = 10.dp),
                                        verticalAlignment = Alignment.CenterVertically
                                    ) {
                                        Text(a.label, color = Amy.Text, fontSize = 13.sp, fontWeight = FontWeight.Medium, modifier = Modifier.weight(1f))
                                        Text(
                                            if (waiting) "Aperte uma tecla…" else Bindings.keyName(s.keys[a.id]),
                                            color = if (waiting) Color.White else Amy.AccentHi, fontSize = 12.sp,
                                            fontWeight = FontWeight.SemiBold, fontFamily = FontFamily.Monospace
                                        )
                                    }
                                }
                                SetDivider()
                                SetPrefButton("Restaurar teclas padrão", "Setas, X/Z, Enter, Backspace, A/S, Espaço, R, C/V") { app.capturing = null; app.resetKeys() }
                            }
                            SetSectionHeader("TECLAS FIXAS")
                            SetSectionCard {
                                SetCreditRow("Jogo", "Esc ou P pausa · F5 salva o estado · F8 carrega · F6/F7 trocam o slot · F2 reinicia")
                                SetDivider()
                                SetCreditRow("Janela", "F11 ou Alt+Enter liga e desliga a tela cheia")
                            }
                            SetSectionHeader("CONTROLE (XBOX OU COMPATÍVEL)")
                            SetSectionCard {
                                SetCreditRow("Botões", "Direcional ou analógico · B = A · A = B · Start · Back = Select · LB/RB = L/R")
                                SetDivider()
                                SetCreditRow("Extras", "RT acelera · LT volta no tempo · Y/X = turbo A/B")
                            }
                            SetSectionHeader("COMPORTAMENTO")
                            SetSectionCard {
                                SetSwitchRow("Pausar ao trocar de janela", "Pausa o jogo quando você clica em outro programa", s.pauseOnFocusLoss) {
                                    s.pauseOnFocusLoss = it; app.changed()
                                }
                            }
                        }

                        "Vídeo" -> {
                            SetSectionHeader("TELA E PROPORÇÃO")
                            SetSectionCard {
                                SetSwitchRow("Tela cheia", "Também com F11 ou Alt+Enter", app.fullscreen) { toggleFullscreen() }
                                SetDivider()
                                SetSwitchRow("Ampliação inteira", "Pixels todos do mesmo tamanho, com bordas pretas", s.integerScale) { s.integerScale = it; app.changed() }
                                SetDivider()
                                SetChoiceRow("Filtro de imagem", filterNames, s.filter) { s.filter = it; app.changed() }
                            }
                            SetSectionHeader("CALIBRAÇÃO DE COR")
                            SetSectionCard {
                                SetSwitchRow("Cores de tela LCD", "Imita as cores mais suaves da tela original", s.lcdColor) { s.lcdColor = it; app.changed() }
                                SetDivider()
                                SetChoiceRow("Paleta GB", listOf("Verde", "Cinza", "Âmbar", "Contraste"), s.dmgPalette) { s.dmgPalette = it; app.changed() }
                            }
                            SetSectionHeader("INDICADORES")
                            SetSectionCard {
                                SetSwitchRow("Mostrar FPS", "Quadros por segundo no canto da tela", s.showFps) { s.showFps = it; app.changed() }
                            }
                        }

                        "Áudio" -> {
                            SetSectionHeader("SAÍDA DE SOM")
                            SetSectionCard {
                                SetSwitchRow("Som ativado", "Liga e desliga todo o som do jogo", !s.mute) { s.mute = !it; app.changed() }
                                SetDivider()
                                SetSliderPref("Volume", "${(s.volume * 100).roundToInt()}%", s.volume, 0f..1f) { s.volume = it; app.changed() }
                            }
                            SetSectionHeader("DESEMPENHO E VELOCIDADE")
                            SetSectionCard {
                                val speeds = listOf(2, 3, 4, 6, 8, 10)
                                SetChoiceRow("Avanço rápido (segurar ${Bindings.keyName(s.keys["fast"])})", speeds.map { "${it}x" }, speeds.indexOf(s.ffSpeed).coerceAtLeast(0)) {
                                    s.ffSpeed = speeds[it]; app.changed()
                                }
                                SetDivider()
                                SetSwitchRow("Voltar no tempo (Rewind)", "Guarda o histórico para voltar alguns segundos", s.rewind) { s.rewind = it; app.changed() }
                            }
                        }

                        "Sistema" -> {
                            SetSectionHeader("BIBLIOTECA E ROMS")
                            SetSectionCard {
                                SetPrefButton("Escolher pasta de jogos", s.romFolder.ifBlank { "Nenhuma pasta escolhida" }) {
                                    chooseFolder(s.romFolder)?.let { s.romFolder = it.absolutePath; app.changed(); app.refreshLibrary() }
                                }
                                SetDivider()
                                SetPrefButton("Adicionar um jogo", ".gb, .gbc, .gba, .sfc, .smc, .sms, .gg, .sg ou .zip") {
                                    chooseRomFile()?.let { f -> app.addFile(f)?.let { app.showToast("Jogo adicionado: ${it.title}") } }
                                }
                                SetDivider()
                                SetPrefButton("Procurar jogos novos na pasta", "Atualiza a biblioteca") { app.refreshLibrary(); app.showToast("Biblioteca atualizada") }
                            }
                            SetSectionHeader("BACKUP COMPLETO (.ZIP) E ARMAZENAMENTO")
                            SetSectionCard {
                                SetPrefButton("Exportar saves e estados (.zip)", "Cópia de segurança de tudo") {
                                    val stamp = SimpleDateFormat("yyyyMMdd-HHmm", Locale.US).format(Date())
                                    chooseSaveFile("Amethyst-Saves-$stamp.zip")?.let { f ->
                                        app.showToast(if (app.storage.exportBackup(f)) "Backup exportado: ${f.name}" else "Erro ao exportar o backup")
                                    }
                                }
                                SetDivider()
                                SetPrefButton("Restaurar de um .zip", "Guarda uma cópia do que existe antes de restaurar") {
                                    chooseZipFile()?.let { f -> app.showToast(if (app.storage.restoreZip(f)) "Saves restaurados do backup" else "Erro ao restaurar o backup") }
                                }
                                SetDivider()
                                SetPrefButton("Abrir a pasta de dados", AppDirs.root.absolutePath) {
                                    runCatching { java.awt.Desktop.getDesktop().open(AppDirs.root) }
                                }
                            }
                            SetSectionHeader("SOBRE, CRÉDITOS E LICENÇAS")
                            SetSectionCard {
                                SetCreditRow("Aviso legal", NINTENDO_DISCLAIMER)
                                SetDivider()
                                SetCreditRow("Licença do Amethyst", "© 2026 Irinel Studio. Software livre sob a GNU GPL versão 3 (GPLv3).")
                                SetDivider()
                                SetCreditRow("Filtro xBR", "Algoritmo por Hyllian; limiares de cor (hqx) por Maxim Stepin.")
                                SetDivider()
                                SetCreditRow("Filtro Scale2x", "Algoritmo de Andrea Mazzoleni.")
                                SetDivider()
                                SetCreditRow("Sinopses dos jogos", "Fonte: Wikipédia (CC BY-SA). Textos dos colaboradores da Wikipédia.")
                                SetDivider()
                                SetCreditRow("Dados dos jogos", "Fonte: Wikidata (CC0).")
                                SetDivider()
                                SetCreditRow("Capas dos jogos", "Baixadas do acervo libretro-thumbnails. As capas pertencem aos respectivos donos dos jogos.")
                                SetDivider()
                                SetCreditRow("Compose Multiplatform e Skia", "© JetBrains e Google. Licença Apache 2.0 e BSD.")
                            }
                        }
                    }
                }
            }
        }
    }
}
