// Roda uma ROM sem Android e imprime o resultado. Uso:
//   rom_runner gb  <rom> [frames]   -> testes Blargg (resultado em $A000, SRAM)
//   rom_runner gba <rom> [frames]   -> testes jsmolka (r12 == 0 = passou)
//   rom_runner smoke <gb|gba> <rom> [frames] -> só confere que roda e desenha algo
// Código de saída: 0 = passou, 1 = falhou, 2 = erro de uso/ROM.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
// Acesso ao VRAM para ler o texto que os testes Blargg escrevem na tela (sem mexer no núcleo).
#define private public
#include "gb_core.hpp"
#undef private
#include "gba_core.hpp"

static bool readFile(const char* p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !out.empty();
}
static int distinctColors(const uint32_t* fb, int n) {
    std::vector<uint32_t> v(fb, fb + n);
    std::sort(v.begin(), v.end());
    return (int)(std::unique(v.begin(), v.end()) - v.begin());
}

static int runGb(const std::vector<uint8_t>& rom, int frames, bool smoke) {
    static GbCore core;
    core.loadRom(rom.data(), rom.size(), 0);
    for (int i = 0; i < frames; i++) {
        core.runFrame(true, nullptr, true, 0.f, 1, false);
        if (!smoke && i % 30 == 29) {
            std::string t;
            for (int k = 0; k < 18 * 32; k++) { uint8_t c = core.vram_[0x1800 + k]; t += (c >= 32 && c < 127) ? (char)c : ' '; }
            if (t.find("Passed") != std::string::npos) { std::printf("frame %d: Passed\n", i); return 0; }
            if (t.find("Failed") != std::string::npos) {
                std::string o; for (int r = 0; r < 18; r++) o += t.substr(r * 32, 20) + "|";
                std::printf("frame %d: Failed: %s\n", i, o.c_str()); return 1;
            }
        }
        const uint8_t* s = core.getSramData();
        if (!smoke && core.getSramSize() >= 4 && s[1] == 0xDE && s[2] == 0xB0 && s[3] == 0x61 && s[0] != 0x80) {
            std::printf("frame %d: status=%u texto=\"%s\"\n", i, s[0], (const char*)(s + 4));
            return s[0] == 0 ? 0 : 1;
        }
    }
    if (smoke) {
        int c = distinctColors(core.framebuffer(), 160 * 144);
        std::printf("smoke gb: %d frames, %d cores na tela\n", frames, c);
        return c > 1 ? 0 : 1;
    }
    std::printf("sem resultado em %d frames\n", frames);
    return 1;
}

static int runGba(const std::vector<uint8_t>& rom, int frames, bool smoke) {
    static gba::GBA gba;
    if (!gba.load_rom(rom)) { std::printf("ROM GBA invalida\n"); return 2; }
    gba.reset();
    for (int i = 0; i < frames; i++) gba.run_frame(nullptr, true, 0.f, 1, true);
    if (smoke) {
        gba.run_frame(nullptr, true, 0.f, 1, false);
        int c = distinctColors(gba.framebuffer(), 240 * 160);
        std::printf("smoke gba: %d frames, %d cores na tela\n", frames, c);
        return c > 1 ? 0 : 1;
    }
    unsigned r12 = gba.cpu.r[12];
    std::printf("r12=%u (0 = passou, outro = numero do teste que falhou)\n", r12);
    return r12 == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
    bool smoke = argc > 1 && !std::strcmp(argv[1], "smoke");
    int a = smoke ? 2 : 1;
    if (argc < a + 2) { std::fprintf(stderr, "uso: rom_runner [smoke] <gb|gba> <rom> [frames]\n"); return 2; }
    std::string sys = argv[a];
    std::vector<uint8_t> rom;
    if (!readFile(argv[a + 1], rom)) { std::fprintf(stderr, "nao li %s\n", argv[a + 1]); return 2; }
    int frames = argc > a + 2 ? std::atoi(argv[a + 2]) : 3600;
    if (sys == "gb") return runGb(rom, frames, smoke);
    if (sys == "gba") return runGba(rom, frames, smoke);
    return 2;
}
