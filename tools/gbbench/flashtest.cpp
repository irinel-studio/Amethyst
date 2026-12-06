// Teste do chip de save Flash 128K do GBA (o do Pokémon FireRed/Ruby/Emerald).
// Simula o que a biblioteca da Nintendo faz: apagar cada setor, gravar byte a byte, trocar de banco
// e conferir, 5 saves seguidos. Antes da correção, do 2º save em diante o apagar nunca funcionava.
//
// Compilar: clang++ -std=c++17 -O1 -Itools/gbbench/host_stub -Iandroid/app/src/main/cpp \
//   tools/gbbench/flashtest.cpp android/app/src/main/cpp/gba_core.cpp android/app/src/main/cpp/audio_engine.cpp -o flashtest
#include "gba_core.hpp"
#include <cstdio>
#include <cstring>
using namespace gba;
static Bus* B;
#define W(a, v) B->write8(0x0E000000u + (a), (v))
#define R(a) B->read8(0x0E000000u + (a))
static void cmd(u8 c) { W(0x5555, 0xAA); W(0x2AAA, 0x55); W(0x5555, c); }
static void bank(int b) { cmd(0xB0); W(0, b); }
static void erase(int sector) {
    bank(sector >> 4); cmd(0x80); W(0x5555, 0xAA); W(0x2AAA, 0x55); W((sector & 15) << 12, 0x30);
}
static int prog(int sector, int seed, bool verifyOnly) {
    bank(sector >> 4);
    int bad = 0;
    for (int i = 0; i < 4096; i++) {
        u8 v = (u8)(seed + i * 7 + sector);
        if (!verifyOnly) { cmd(0xA0); W((sector & 15) * 4096 + i, v); }
        if (R((sector & 15) * 4096 + i) != v) bad++;
    }
    return bad;
}
int main() {
    std::vector<u8> rom(0x100000, 0);
    const char* tag = "FLASH1M_V103";
    std::memcpy(&rom[0x1000], tag, 12);
    static Bus b; B = &b; b.load_rom(rom);
    cmd(0x90);
    const bool idOk = R(0) == 0x62 && R(1) == 0x13;
    cmd(0xF0);
    int bad = idOk ? 0 : 1;
    for (int save = 0; save < 5; save++) {
        for (int s = 0; s < 32; s++) {
            erase(s);
            bank(s >> 4);
            for (int i = 0; i < 4096; i += 511) if (R((s & 15) * 4096 + i) != 0xFF) bad++;
            bad += prog(s, save * 13 + 1, false);
        }
        for (int s = 0; s < 32; s++) bad += prog(s, save * 13 + 1, true);
    }
    std::printf(bad == 0 ? "OK: flash apaga e grava em 5 saves seguidos\n" : "FALHOU: %d erros\n", bad);
    return bad == 0 ? 0 : 1;
}
