#include "snes_cpu.hpp"
#include <cstdio>
#include <unordered_map>
#include <fstream>
#include <sstream>
#include <string>
using namespace snes;
struct TB {
    std::unordered_map<u32, u8> mem; int cyc = 0;
    u8 read(u32 a) { cyc++; auto it = mem.find(a); return it == mem.end() ? 0 : it->second; }
    void write(u32 a, u8 v) { cyc++; mem[a] = v; }
    void idle() { cyc++; }
};
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::string line; int fails = 0, total = 0, cycfail = 0; int shown = 0;
    while (std::getline(in, line)) {
        std::istringstream ss(line); std::string name; ss >> name;
        TB bus; Cpu65816<TB> c(bus);
        long v[11];
        for (auto& x : v) ss >> x;
        c.PC = v[0]; c.S = v[1]; c.P = v[2]; c.A = v[3]; c.X = v[4]; c.Y = v[5]; c.DBR = v[6]; c.D = v[7]; c.PBR = v[8]; c.E = v[9]; if (c.E) c.S = 0x100 | (c.S & 0xFF); if (c.P & 0x10) { c.X &= 0xFF; c.Y &= 0xFF; }
        for (int i = 0; i < v[10]; i++) { long a, b; ss >> a >> b; bus.mem[a] = b; }
        long f[11]; for (auto& x : f) ss >> x;
        std::vector<std::pair<long,long>> fr(f[10]); for (auto& p : fr) ss >> p.first >> p.second;
        long ncyc; ss >> ncyc;
        u16 pc0 = c.PC; c.step(); for (int g = 0; g < 70000 && c.PC == pc0 && (bus.mem[(u32)c.PBR<<16|pc0] == 0x54 || bus.mem[(u32)c.PBR<<16|pc0] == 0x44); g++) c.step();
        total++;
        bool ok = c.PC == f[0] && c.S == f[1] && c.P == f[2] && c.A == f[3] && c.X == f[4] && c.Y == f[5] && c.DBR == f[6] && c.D == f[7] && c.PBR == f[8] && c.E == (bool)f[9];
        for (auto& p : fr) if (bus.mem[p.first] != p.second) { if (ok && shown < 3) printf("RAM %06lX got %02X want %02lX\n", p.first, bus.mem[p.first], p.second); ok = false; }
        if (!ok) { fails++; if (shown++ < 3) printf("FAIL %s: got pc=%04X s=%04X p=%02X a=%04X x=%04X y=%04X dbr=%02X d=%04X pbr=%02X e=%d | want pc=%04lX s=%04lX p=%02lX a=%04lX x=%04lX y=%04lX dbr=%02lX d=%04lX pbr=%02lX e=%ld\n", name.c_str(), c.PC, c.S, c.P, c.A, c.X, c.Y, c.DBR, c.D, c.PBR, c.E, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9]); }
        else if (bus.cyc != ncyc) { cycfail++; if (shown++ < 3) printf("CYC %s: got %d want %ld\n", name.c_str(), bus.cyc, ncyc); }
    }
    printf("%s: %d/%d falhas, %d ciclos errados\n", argv[1], fails, total, cycfail);
    return fails || cycfail;
}
