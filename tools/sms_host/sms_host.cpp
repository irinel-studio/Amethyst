// Ferramenta de teste do núcleo Master System / Game Gear no PC (Linux): roda uma ROM por N quadros sem tela
// e salva a última imagem (PPM) e, se pedido, o som (WAV estéreo de 44,1 kHz).
// Uso: sms_host rom.sms|rom.gg quadros saida.ppm [saida.wav] [teclas_hex] [quadro_teclas]
#include "sms_core.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "uso: %s rom quadros saida.ppm [saida.wav] [teclas] [quadro]\n", argv[0]); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<unsigned char> rom((std::istreambuf_iterator<char>(f)), {});
    const std::string name = argv[1];
    const bool gg = name.size() > 3 && (name.substr(name.size() - 3) == ".gg" || name.substr(name.size() - 3) == ".GG");
    static sms::Sms s;
    if (!s.load_rom(rom.data(), rom.size(), gg)) { std::fprintf(stderr, "ROM inválida\n"); return 1; }
    std::printf("%s mapper=%d tamanho=%zu\n", gg ? "Game Gear" : "Master System", s.mapper(), s.rom_size());
    const int frames = std::atoi(argv[2]);
    std::vector<float> audio;
    if (argc > 4) s.audio_tap = &audio;
    const unsigned keys = argc > 5 ? (unsigned)std::strtoul(argv[5], nullptr, 16) : 0;
    const int key_frame = argc > 6 ? std::atoi(argv[6]) : 0;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        s.set_keys((i >= key_frame && i < key_frame + 10) ? (sms::u16)keys : 0);
        s.run_frame(nullptr, false, 1.0f, false);
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%d quadros em %.0f ms (%.1f quadros/s)\n", frames, ms, frames * 1000.0 / ms);
    FILE* o = std::fopen(argv[3], "wb");
    const int w = s.width(), h = s.height();
    std::fprintf(o, "P6 %d %d 255\n", w, h);
    const unsigned* fb = s.framebuffer();
    for (int i = 0; i < w * h; ++i) { unsigned c = fb[i]; unsigned char px[3] = {(unsigned char)c, (unsigned char)(c >> 8), (unsigned char)(c >> 16)}; std::fwrite(px, 1, 3, o); }
    std::fclose(o);
    if (argc > 4) {
        // o PSG gera 223,7 kHz: média de blocos de 5 para ~44,7 kHz (só para ouvir o teste)
        std::vector<short> pcm;
        for (size_t i = 0; i + 10 <= audio.size(); i += 10) {
            float l = 0, r = 0;
            for (int k = 0; k < 5; ++k) { l += audio[i + k * 2]; r += audio[i + k * 2 + 1]; }
            pcm.push_back((short)(l / 5 * 30000)); pcm.push_back((short)(r / 5 * 30000));
        }
        FILE* wv = std::fopen(argv[4], "wb");
        unsigned n = (unsigned)pcm.size() * 2;
        auto u32 = [&](unsigned v) { std::fwrite(&v, 4, 1, wv); };
        auto u16 = [&](unsigned short v) { std::fwrite(&v, 2, 1, wv); };
        std::fwrite("RIFF", 1, 4, wv); u32(36 + n); std::fwrite("WAVEfmt ", 1, 8, wv); u32(16); u16(1); u16(2); u32(44744); u32(178976); u16(4); u16(16);
        std::fwrite("data", 1, 4, wv); u32(n); std::fwrite(pcm.data(), 2, pcm.size(), wv); std::fclose(wv);
        long peak = 0; for (short v : pcm) peak = std::max(peak, (long)std::abs(v));
        std::printf("som: %zu amostras, pico %ld\n", pcm.size() / 2, peak);
    }
    return 0;
}
