package com.irinelstudio.amethyst.desktop

import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.nativeKeyCode

/** Uma ação que pode ter tecla: direção ou botão (bits de Emulator.DIR_* / Emulator.BTN_*). */
data class KeyAction(val id: String, val label: String, val isDir: Boolean, val bit: Int, val default: Key)

object Bindings {
    val actions = listOf(
        KeyAction("up", "Cima", true, Emulator.DIR_UP, Key.DirectionUp),
        KeyAction("down", "Baixo", true, Emulator.DIR_DOWN, Key.DirectionDown),
        KeyAction("left", "Esquerda", true, Emulator.DIR_LEFT, Key.DirectionLeft),
        KeyAction("right", "Direita", true, Emulator.DIR_RIGHT, Key.DirectionRight),
        KeyAction("a", "A", false, Emulator.BTN_A, Key.X),
        KeyAction("b", "B", false, Emulator.BTN_B, Key.Z),
        KeyAction("start", "Start", false, Emulator.BTN_START, Key.Enter),
        KeyAction("select", "Select", false, Emulator.BTN_SELECT, Key.Backspace),
        KeyAction("x", "X (SNES)", false, Emulator.BTN_X, Key.D),
        KeyAction("y", "Y (SNES)", false, Emulator.BTN_Y, Key.F),
        KeyAction("l", "L (GBA/SNES)", false, Emulator.BTN_L, Key.A),
        KeyAction("r", "R (GBA/SNES)", false, Emulator.BTN_R, Key.S),
        KeyAction("fast", "Acelerar (segurar)", false, Emulator.FAST, Key.Spacebar),
        KeyAction("rewind", "Voltar no tempo (segurar)", false, Emulator.REWIND, Key.R),
        KeyAction("turboA", "Turbo A", false, Emulator.TURBO_A, Key.C),
        KeyAction("turboB", "Turbo B", false, Emulator.TURBO_B, Key.V),
    )

    fun defaults(): Map<String, Long> = actions.associate { it.id to it.default.keyCode }

    fun toBits(keys: Map<String, Long>): Map<Long, Pair<Boolean, Int>> =
        actions.mapNotNull { a -> keys[a.id]?.let { it to (a.isDir to a.bit) } }.toMap()

    /** Nome da tecla em português, como aparece no teclado. */
    fun keyName(code: Long?): String {
        if (code == null) return "Nenhuma"
        return when (val key = Key(code)) {
            Key.DirectionUp -> "Seta para cima"
            Key.DirectionDown -> "Seta para baixo"
            Key.DirectionLeft -> "Seta para a esquerda"
            Key.DirectionRight -> "Seta para a direita"
            Key.Spacebar -> "Espaço"
            Key.Enter -> "Enter"
            Key.Backspace -> "Backspace"
            Key.ShiftLeft, Key.ShiftRight -> "Shift"
            Key.CtrlLeft, Key.CtrlRight -> "Ctrl"
            Key.AltLeft, Key.AltRight -> "Alt"
            Key.Tab -> "Tab"
            else -> java.awt.event.KeyEvent.getKeyText(key.nativeKeyCode)
        }
    }
}
