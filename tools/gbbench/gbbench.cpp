// Benchmark do núcleo GB/GBC do Amethyst, sem tela nem som de verdade.
// Roda N quadros de uma ROM o mais rápido possível e mostra:
//  - quadros por segundo do núcleo (quanto maior, mais folga em celular fraco)
//  - um "hash" da imagem e do som, para conferir que uma otimização não mudou o resultado.
//
// Uso: gbbench <rom> [quadros=3600] [modelo 0=auto 1=DMG 2=CGB] [render 1/0] [som 1/0]
//
// Compilar no PC (Linux):   veja build_host.sh
// Compilar para o Android:  veja build_android.sh (roda via adb shell em /data/local/tmp)
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "gb_core.hpp"

static uint64_t fnv(uint64_t h, const void* p, size_t n) {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 0x100000001B3ull; }
    return h;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "uso: %s <rom> [quadros] [modelo] [render] [som]\n", argv[0]);
        return 2;
    }
    const int frames = argc > 2 ? std::atoi(argv[2]) : 3600;
    const int model = argc > 3 ? std::atoi(argv[3]) : 0;
    const bool render = argc > 4 ? std::atoi(argv[4]) != 0 : true;
    const bool sound = argc > 5 ? std::atoi(argv[5]) != 0 : true;

    FILE* f = std::fopen(argv[1], "rb");
    if (!f) { std::perror("rom"); return 1; }
    std::vector<uint8_t> rom;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    std::fclose(f);

    static GbCore core;  // grande demais para a pilha
    static AudioEngine audio;
    core.loadRom(rom.data(), rom.size(), model);

    uint64_t hv = 0xCBF29CE484222325ull, ha = hv;
    std::vector<float> out(2 * 1024);
    double worstMs = 0.0;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        // Entrada fixa: aperta START e A de vez em quando para sair das telas de título.
        int ph = i % 240;
        uint8_t btn = 15;
        if (ph >= 60 && ph < 66) btn &= ~8;   // START
        if (ph >= 150 && ph < 156) btn &= ~1; // A
        core.setInput(15, btn);
        auto f0 = std::chrono::steady_clock::now();
        core.runFrame(!render, &audio, !sound, 1.0f, 1, false);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - f0).count();
        if (i > 30 && ms > worstMs) worstMs = ms;
        if (sound) {
            int avail = audio.available();
            if (avail > 1024) avail = 1024;
            if (avail > 0) {
                audio.onAudioReady(out.data(), avail);
                ha = fnv(ha, out.data(), sizeof(float) * 2 * avail);
            }
        }
        if (render && (i % 30) == 29) hv = fnv(hv, core.framebuffer(), 160 * 144 * 4);
    }
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("rom=%s cgb=%d frames=%d tempo=%.3fs fps=%.1f (x%.1f da velocidade real) pior_quadro=%.2fms video=%016llx som=%016llx\n",
                argv[1], core.isCgb() ? 1 : 0, frames, sec, frames / sec, frames / sec / 59.7275, worstMs,
                static_cast<unsigned long long>(hv), static_cast<unsigned long long>(ha));
    return 0;
}
