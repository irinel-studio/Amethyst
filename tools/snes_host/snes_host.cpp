// Ferramenta de teste do núcleo SNES no PC (Linux): roda uma ROM por N quadros sem tela e salva
// a última imagem (PPM) e, se pedido, o som (WAV de 32 kHz).
// Uso: snes_host rom.sfc quadros saida.ppm [saida.wav] [teclas_hex] [quadro_teclas]
#include "snes_core.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "uso: %s rom quadros saida.ppm [saida.wav] [teclas] [quadro]\n", argv[0]); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<unsigned char> rom((std::istreambuf_iterator<char>(f)), {});
    static snes::Snes s;
    if (!s.load_rom(rom.data(), rom.size())) { std::fprintf(stderr, "ROM inválida\n"); return 1; }
    std::printf("título: '%s' mapa=%d pal=%d sram=%zu\n", s.title().c_str(), s.map_mode(), (int)s.is_pal(), s.save_size());
    const int frames = std::atoi(argv[2]);
    std::vector<short> audio;
    if (argc > 4) s.audio_tap = &audio;
    const unsigned keys = argc > 5 ? (unsigned)std::strtoul(argv[5], nullptr, 16) : 0;
    const int key_frame = argc > 6 ? std::atoi(argv[6]) : 0;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        s.set_keys((i >= key_frame && i < key_frame + 10) ? (snes::u16)keys : 0);
        s.run_frame(nullptr, false, 1.0f, false);
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%d quadros em %.0f ms (%.1f quadros/s)\n", frames, ms, frames * 1000.0 / ms);
    FILE* o = std::fopen(argv[3], "wb");
    std::fprintf(o, "P6 256 224 255\n");
    const unsigned* fb = s.framebuffer();
    for (int i = 0; i < 256 * 224; ++i) { unsigned c = fb[i]; unsigned char px[3] = {(unsigned char)c, (unsigned char)(c >> 8), (unsigned char)(c >> 16)}; std::fwrite(px, 1, 3, o); }
    std::fclose(o);
    if (argc > 4) {
        FILE* w = std::fopen(argv[4], "wb");
        unsigned n = (unsigned)audio.size() * 2;
        auto u32 = [&](unsigned v) { std::fwrite(&v, 4, 1, w); };
        auto u16 = [&](unsigned short v) { std::fwrite(&v, 2, 1, w); };
        std::fwrite("RIFF", 1, 4, w); u32(36 + n); std::fwrite("WAVEfmt ", 1, 8, w); u32(16); u16(1); u16(2); u32(32000); u32(128000); u16(4); u16(16);
        std::fwrite("data", 1, 4, w); u32(n); std::fwrite(audio.data(), 2, audio.size(), w); std::fclose(w);
        long peak = 0; for (short v : audio) peak = std::max(peak, (long)std::abs(v));
        std::printf("som: %zu amostras, pico %ld\n", audio.size() / 2, peak);
    }
    return 0;
}
