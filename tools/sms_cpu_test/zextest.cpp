// Roda os exercitadores de instruções Z80 (zexdoc/zexall, programas CP/M) no Z80 do núcleo SMS/GG.
// Uso: zextest zexdoc.com
#include "sms_z80.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
struct Bus {
    sms::u8 mem[65536]{};
    bool done = false;
    sms::u8 read(sms::u16 a) { return mem[a]; }
    void write(sms::u16 a, sms::u8 v) { mem[a] = v; }
    sms::u8 in(sms::u16) { return 0xFF; }
    void out(sms::u16, sms::u8) {}
    bool irq() { return false; }
};
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<unsigned char> prog((std::istreambuf_iterator<char>(f)), {});
    static Bus bus;
    sms::Z80<Bus> cpu(bus);
    for (size_t i = 0; i < prog.size(); ++i) bus.mem[0x100 + i] = prog[i];
    bus.mem[0] = 0x76;            // warm boot -> HALT = fim
    bus.mem[5] = 0xC9;            // BDOS: tratado abaixo
    cpu.pc = 0x100; cpu.sp = 0xF000;
    unsigned long long total = 0;
    for (;;) {
        if (cpu.pc == 5) {
            if (cpu.c == 2) std::putchar(cpu.e);
            else if (cpu.c == 9) { for (unsigned a = (cpu.d << 8 | cpu.e); bus.mem[a] != '$'; ++a) std::putchar(bus.mem[a]); }
            std::fflush(stdout);
        }
        if (cpu.pc == 0 && total > 0) break;
        total += cpu.step();
    }
    std::printf("\n%llu T-states\n", total);
    return 0;
}
