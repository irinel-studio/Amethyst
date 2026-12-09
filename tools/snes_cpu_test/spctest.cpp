#include "snes_spc.hpp"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
using namespace snes;
struct TB { u8 mem[65536]; u8 read(u16 a) { return mem[a]; } void write(u16 a, u8 v) { mem[a] = v; } };
int main(int, char** argv) {
    std::ifstream in(argv[1]); std::string line; int fails = 0, total = 0, cycfail = 0, shown = 0;
    static TB bus;
    while (std::getline(in, line)) {
        std::istringstream ss(line); std::string name; ss >> name;
        Spc700<TB> c(bus);
        long v[7]; for (auto& x : v) ss >> x;
        c.PC = v[0]; c.A = v[1]; c.X = v[2]; c.Y = v[3]; c.SP = v[4]; c.PSW = v[5];
        for (int i = 0; i < v[6]; i++) { long a, b; ss >> a >> b; bus.mem[a] = b; }
        long f[7]; for (auto& x : f) ss >> x;
        std::vector<std::pair<long,long>> fr(f[6]); for (auto& p : fr) ss >> p.first >> p.second;
        long ncyc; ss >> ncyc;
        int cyc = c.step();
        total++;
        bool ok = c.PC == f[0] && c.A == f[1] && c.X == f[2] && c.Y == f[3] && c.SP == f[4] && c.PSW == f[5];
        for (auto& p : fr) if (bus.mem[p.first] != p.second) ok = false;
        if (!ok) { fails++; if (shown++ < 3) printf("FAIL %s: got pc=%04X a=%02X x=%02X y=%02X sp=%02X psw=%02X | want pc=%04lX a=%02lX x=%02lX y=%02lX sp=%02lX psw=%02lX\n", name.c_str(), c.PC, c.A, c.X, c.Y, c.SP, c.PSW, f[0], f[1], f[2], f[3], f[4], f[5]); }
        else if (cyc != ncyc) { cycfail++; if (shown++ < 3) printf("CYC %s: got %d want %ld\n", name.c_str(), cyc, ncyc); }
    }
    printf("%s: %d/%d falhas, %d ciclos errados\n", argv[1], fails, total, cycfail);
    return fails || cycfail;
}
