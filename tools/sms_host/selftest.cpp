// Testes rápidos do núcleo SMS/GG: troca de bancos (Sega e Codemasters), RAM de bateria, save state determinístico.
// Uso: selftest rom_de_teste.sms   (gerada por make_testrom.py)
#include "sms_core.hpp"
#include <cstdio>
#include <fstream>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FALHOU: %s (linha %d)\n", #c, __LINE__); ++fails; } } while (0)
static unsigned hash(const sms::Sms& s, int n) { unsigned h = 2166136261u; const unsigned* f = s.framebuffer(); for (int i = 0; i < n; ++i) h = (h ^ f[i]) * 16777619u; return h; }
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<unsigned char> rom((std::istreambuf_iterator<char>(f)), {});
    {   // save state: voltar e rodar de novo dá exatamente o mesmo quadro
        static sms::Sms s; s.load_rom(rom.data(), rom.size(), false);
        for (int i = 0; i < 40; ++i) s.run_frame();
        auto st = s.save_state();
        for (int i = 0; i < 30; ++i) s.run_frame();
        const unsigned a = hash(s, 256 * 192);
        CHECK(s.load_state(st.data(), st.size()));
        for (int i = 0; i < 30; ++i) s.run_frame();
        CHECK(hash(s, 256 * 192) == a);
        CHECK(!s.load_state(st.data(), 100));
    }
    {   // mapper Sega: 8 bancos de 16 KB, cada um cheio com o próprio número
        std::vector<unsigned char> big(8 * 0x4000);
        for (size_t i = 0; i < big.size(); ++i) big[i] = (unsigned char)(i / 0x4000);
        static sms::Sms s; s.load_rom(big.data(), big.size(), false);
        CHECK(s.read(0x4000) == 1 && s.read(0x8000) == 2 && s.read(0x0000) == 0);
        s.write(0xFFFF, 5); s.write(0xFFFE, 6); s.write(0xFFFD, 3);
        CHECK(s.read(0x8000) == 5 && s.read(0x4000) == 6 && s.read(0x2000) == 3 && s.read(0x0100) == 0);
        s.write(0xFFFF, 13);   // 13 mod 8 = 5
        CHECK(s.read(0x8000) == 5);
        // RAM de bateria em $8000
        CHECK(s.save_size() == 0);
        s.write(0xFFFC, 8); s.write(0x8000, 0x42);
        CHECK(s.read(0x8000) == 0x42 && s.save_dirty() && s.save_size() == 0x8000);
        s.write(0xFFFC, 0);  CHECK(s.read(0x8000) == 5);
        s.write(0xFFFC, 12); s.write(0x8000, 0x77);   // segundo banco de RAM
        s.write(0xFFFC, 8); CHECK(s.read(0x8000) == 0x42);
        // espelho da RAM do sistema
        s.write(0xC123, 0x99); CHECK(s.read(0xE123) == 0x99);
    }
    {   // Codemasters: cabeçalho com checksum em $7FE0 e troca por escrita em $0000/$4000/$8000
        std::vector<unsigned char> big(8 * 0x4000);
        for (size_t i = 0; i < big.size(); ++i) big[i] = (unsigned char)(i / 0x4000);
        unsigned short w0 = 0x1234, w1 = 0x0506, w2 = 0x0708, chk = (unsigned short)(w0 + w1 + w2), inv = (unsigned short)(0x10000 - chk);
        unsigned short v[5] = {w0, w1, w2, chk, inv};
        for (int i = 0; i < 5; ++i) { big[0x7FE0 + i * 2] = (unsigned char)v[i]; big[0x7FE1 + i * 2] = (unsigned char)(v[i] >> 8); }
        static sms::Sms s; s.load_rom(big.data(), big.size(), false);
        CHECK(s.mapper() == 1);
        s.write(0x8000, 4); s.write(0x4000, 2);
        CHECK(s.read(0x8100) == 4 && s.read(0x4100) == 2);
    }
    std::printf(fails ? "%d falha(s)\n" : "Tudo certo.\n", fails);
    return fails ? 1 : 0;
}
