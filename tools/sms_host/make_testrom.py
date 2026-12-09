#!/usr/bin/env python3
"""Gera uma ROM de teste (32 KB) de Master System: liga o VDP, desenha fundo, um sprite, e toca um tom no PSG.
A cada interrupção de quadro um contador sobe e muda a cor do fundo. Uso: make_testrom.py saida.sms|saida.gg"""
import sys
code = bytearray()
def emit(*b): code.extend(b)
def out_bf(v): emit(0x3E, v, 0xD3, 0xBF)
def vdp_reg(r, v): out_bf(v); out_bf(0x80 | r)
def set_addr(a, kind):  # kind 0x40 = escrita VRAM, 0xC0 = CRAM
    out_bf(a & 0xFF); out_bf(((a >> 8) & 0x3F) | kind)
def out_be(v): emit(0x3E, v, 0xD3, 0xBE)
emit(0xF3, 0xED, 0x56, 0x31, 0xF0, 0xDF)           # di; im 1; ld sp,DFF0
for r, v in [(0,0x04),(1,0x60),(2,0xFF),(5,0xFF),(6,0xFB),(7,0x00),(8,0),(9,0),(10,0xFF)]: vdp_reg(r, v)
set_addr(0, 0xC0)
gg = sys.argv[1].endswith('.gg')
pal = [0x00,0x3F,0x03,0x0C,0x30,0x0F,0x3C,0x33] * 4
for i, c in enumerate(pal):
    if gg:  # 12 bits: dois bytes por cor
        r, g, b = (c & 3) * 5, ((c >> 2) & 3) * 5, ((c >> 4) & 3) * 5
        out_be(r | g << 4); out_be(b)
    else: out_be(c)
set_addr(0x20, 0x40)   # tile 1: cor 1 sólida; tile 2: cor 2 com bordas (xadrez de linhas)
for row in range(8): [out_be(v) for v in (0xFF, 0, 0, 0)]
for row in range(8): [out_be(v) for v in ((0xFF, 0xFF, 0, 0) if row % 2 == 0 else (0x00, 0xFF, 0, 0))]
for row in range(8): [out_be(v) for v in (0x00, 0x00, 0xFF, 0)]   # tile 3: cor 4
# nametable (0x3800): 24 linhas x 32 colunas, tiles alternando 1,2,3
set_addr(0x3800, 0x40)
emit(0x21, 0x00, 0x03)                              # ld hl,0x0300 (768 entradas)
loop = len(code)
emit(0x7D, 0xE6, 0x03, 0xB7, 0x20, 0x02, 0x3E, 0x01)  # a=l&3; or a; jr nz,+2; ld a,1  (tile 0->1)
emit(0xD3, 0xBE, 0xAF, 0xD3, 0xBE)                  # out (BE),a ; xor a ; out (BE),a
emit(0x2B, 0x7C, 0xB5, 0x20, (loop - (len(code) + 3 + 2)) & 0xFF)  # dec hl; ld a,h; or l; jr nz,loop
set_addr(0x3F00, 0x40); out_be(30); out_be(0x2F); out_be(0xD0)   # sprite 0: Y=30 ; sprite 1: Y=0x2F (nada) ; fim
set_addr(0x3F80, 0x40); out_be(101); out_be(2); out_be(123); out_be(3)
# PSG: tom 0 com período 0x0FE, volume 0
emit(0x3E, 0x8E, 0xD3, 0x7F, 0x3E, 0x0F, 0xD3, 0x7F, 0x3E, 0x90, 0xD3, 0x7F)
emit(0xFB)                                          # ei
main = len(code)
emit(0x3A, 0x00, 0xC0, 0xE6, 0x0F, 0xD3, 0xBF, 0x3E, 0x87, 0xD3, 0xBF)  # ld a,(C000); and 0F; out(BF),a; ld a,87; out (BF),a
emit(0x18, (main - (len(code) + 2)) & 0xFF)
rom = bytearray(0x8000)
rom[0:3] = bytes([0xC3, 0x00, 0x01])   # jp 0100h (o tratador de interrupção fica em 0038h)
rom[0x100:0x100 + len(code)] = code
# tratador de interrupção em 0x38: le o status, incrementa o contador
isr = bytes([0xF5, 0xDB, 0xBF, 0x3A, 0x00, 0xC0, 0x3C, 0x32, 0x00, 0xC0, 0xF1, 0xFB, 0xED, 0x4D])
rom[0x38:0x38 + len(isr)] = isr
# NMI em 0x66 (Pause): só volta
rom[0x66:0x68] = bytes([0xED, 0x45])
rom[0x7FF0:0x7FF8] = b'TMR SEGA'
open(sys.argv[1], 'wb').write(rom)
