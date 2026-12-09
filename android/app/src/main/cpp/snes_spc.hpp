#pragma once
// ============================================================================
//  snes_spc - CPU de som Sony SPC700 (C++17)
//
//  Template sobre o barramento, como a CPU principal:
//      u8   read(u16 a)
//      void write(u16 a, u8 v)
//  step() executa uma instrução e devolve quantos ciclos do SPC700 ela levou.
//  Testada contra o SingleStepTests/spc700 (tools/snes_cpu_test/run_spc.sh).
// ============================================================================
#include <cstdint>
#include <vector>

namespace snes {

using u8 = std::uint8_t;   using s8 = std::int8_t;
using u16 = std::uint16_t; using s16 = std::int16_t;
using u32 = std::uint32_t; using s32 = std::int32_t;

template <class Bus>
class Spc700 {
public:
    explicit Spc700(Bus& b) : bus(b) {}

    enum : u8 { fC = 0x01, fZ = 0x02, fI = 0x04, fH = 0x08, fB = 0x10, fP = 0x20, fV = 0x40, fN = 0x80 };

    u8  A = 0, X = 0, Y = 0, SP = 0xEF, PSW = 0x02;
    u16 PC = 0;
    bool halted = false;   // SLEEP / STOP
    Bus& bus;

    int step() {
        if (halted) return 2;
        const u8 op = fetch();
        extra_ = 0;
        exec(op);
        return kCycles[op] + extra_;
    }

    void serialize(std::vector<u8>& out) const {
        const u8 b[] = { A, X, Y, SP, PSW, (u8)PC, (u8)(PC >> 8), (u8)halted };
        out.insert(out.end(), b, b + sizeof(b));
    }
    bool deserialize(const u8* d, size_t len, size_t& pos) {
        if (pos + 8 > len) return false;
        const u8* b = d + pos; pos += 8;
        A = b[0]; X = b[1]; Y = b[2]; SP = b[3]; PSW = b[4]; PC = (u16)(b[5] | b[6] << 8); halted = b[7];
        return true;
    }

private:
    int extra_ = 0;

    static constexpr u8 kCycles[256] = {
        2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 6, 8,
        2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 4, 6,
        2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 5, 2,
        2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 3, 8,
        2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 6, 6,
        2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 4, 5, 2, 2, 4, 3,
        2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 5, 5,
        2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 6,
        2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 2, 4, 5,
        2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 12, 5,
        3, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 2, 4, 4,
        2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 4,
        3, 8, 4, 5, 4, 5, 4, 7, 2, 5, 6, 4, 5, 2, 4, 9,
        2, 8, 4, 5, 5, 6, 6, 7, 4, 5, 5, 5, 2, 2, 6, 3,
        2, 8, 4, 5, 3, 4, 3, 6, 2, 4, 5, 3, 4, 3, 4, 7,
        2, 8, 4, 5, 4, 5, 5, 6, 3, 4, 5, 4, 2, 2, 4, 7,
    };

    u8  rd(u16 a) { return bus.read(a); }
    void wr(u16 a, u8 v) { bus.write(a, v); }
    u8  fetch() { return rd(PC++); }
    u16 fetch16() { u16 l = fetch(); return (u16)(l | fetch() << 8); }
    u16 dp(u8 a) const { return (u16)(((PSW & fP) ? 0x100 : 0) | a); }
    u8  rdDP(u8 a) { return rd(dp(a)); }
    void wrDP(u8 a, u8 v) { wr(dp(a), v); }
    u16 rdDP16(u8 a) { u16 l = rdDP(a); return (u16)(l | rdDP((u8)(a + 1)) << 8); }
    void push(u8 v) { wr((u16)(0x100 | SP), v); SP--; }
    u8  pull() { SP++; return rd((u16)(0x100 | SP)); }

    void setNZ(u8 v) { PSW = (u8)((PSW & ~(fN | fZ)) | (v & 0x80) | (v ? 0 : fZ)); }
    void setF(u8 f, bool on) { PSW = on ? (u8)(PSW | f) : (u8)(PSW & ~f); }

    u8 adc(u8 a, u8 b) {
        const int r = a + b + (PSW & fC);
        setF(fV, (~(a ^ b) & (a ^ r) & 0x80) != 0);
        setF(fH, ((a ^ b ^ r) & 0x10) != 0);
        setF(fC, r > 0xFF);
        setNZ((u8)r);
        return (u8)r;
    }
    u8 sbc(u8 a, u8 b) { return adc(a, (u8)~b); }
    void cmp(u8 a, u8 b) { const int r = a - b; setF(fC, r >= 0); setNZ((u8)r); }
    u8 asl(u8 v) { setF(fC, v & 0x80); v = (u8)(v << 1); setNZ(v); return v; }
    u8 lsr(u8 v) { setF(fC, v & 1); v >>= 1; setNZ(v); return v; }
    u8 rol(u8 v) { const bool c = PSW & fC; setF(fC, v & 0x80); v = (u8)((v << 1) | c); setNZ(v); return v; }
    u8 ror(u8 v) { const bool c = PSW & fC; setF(fC, v & 1); v = (u8)((v >> 1) | (c << 7)); setNZ(v); return v; }

    void branch(bool take) {
        const s8 off = (s8)fetch();
        if (take) { PC = (u16)(PC + off); extra_ += 2; }
    }

    // Endereços dos modos comuns (o operando ainda não foi lido)
    u16 eaDP() { return dp(fetch()); }
    u16 eaDPX() { return dp((u8)(fetch() + X)); }
    u16 eaDPY() { return dp((u8)(fetch() + Y)); }
    u16 eaAbs() { return fetch16(); }
    u16 eaAbsX() { return (u16)(fetch16() + X); }
    u16 eaAbsY() { return (u16)(fetch16() + Y); }
    u16 eaIndX() { const u8 d = (u8)(fetch() + X); return rdDP16(d); }        // [d+X]
    u16 eaIndY() { const u8 d = fetch(); return (u16)(rdDP16(d) + Y); }        // [d]+Y

    // Operações de A com um operando (ORA/AND/EOR/CMP/ADC/SBC/MOV)
    enum AluOp { OR, AND, EOR, CMP, ADC, SBC };
    u8 alu(int op, u8 a, u8 b) {
        switch (op) {
        case OR: a |= b; setNZ(a); return a;
        case AND: a &= b; setNZ(a); return a;
        case EOR: a ^= b; setNZ(a); return a;
        case CMP: cmp(a, b); return a;
        case ADC: return adc(a, b);
        default: return sbc(a, b);
        }
    }
    void aluGroup(int op, u8 low) {
        u8 v;
        switch (low) {
        case 0x4: v = rd(eaDP()); break;
        case 0x5: v = rd(eaAbs()); break;
        case 0x6: v = rd(dp(X)); break;
        case 0x7: v = rd(eaIndX()); break;
        case 0x8: v = fetch(); break;
        case 0x14: v = rd(eaDPX()); break;
        case 0x15: v = rd(eaAbsX()); break;
        case 0x16: v = rd(eaAbsY()); break;
        case 0x17: v = rd(eaIndY()); break;
        case 0x9: {        // dd, ds
            const u8 s = rdDP(fetch());
            const u16 d = eaDP();
            const u8 r = alu(op, rd(d), s);
            if (op != CMP) wr(d, r);
            return;
        }
        case 0x18: {       // d, #i
            const u8 s = fetch();
            const u16 d = eaDP();
            const u8 r = alu(op, rd(d), s);
            if (op != CMP) wr(d, r);
            return;
        }
        case 0x19: {       // (X), (Y)
            const u8 s = rd(dp(Y));
            const u16 d = dp(X);
            const u8 r = alu(op, rd(d), s);
            if (op != CMP) wr(d, r);
            return;
        }
        default: return;
        }
        A = alu(op, A, v);
    }

    // Operações de bit em memória: m.b (13 bits de endereço + 3 de bit)
    void bitOp(u8 op) {
        const u16 w = fetch16();
        const u16 a = w & 0x1FFF;
        const int b = w >> 13;
        const u8 v = rd(a);
        const bool bit = (v >> b) & 1;
        switch (op) {
        case 0x0A: setF(fC, (PSW & fC) || bit); break;    // OR1 C,m.b
        case 0x2A: setF(fC, (PSW & fC) || !bit); break;   // OR1 C,/m.b
        case 0x4A: setF(fC, (PSW & fC) && bit); break;    // AND1 C,m.b
        case 0x6A: setF(fC, (PSW & fC) && !bit); break;   // AND1 C,/m.b
        case 0x8A: setF(fC, (PSW & fC) != bit); break;    // EOR1 C,m.b
        case 0xAA: setF(fC, bit); break;                  // MOV1 C,m.b
        case 0xCA: wr(a, (u8)((v & ~(1 << b)) | ((PSW & fC) ? (1 << b) : 0))); break;   // MOV1 m.b,C
        case 0xEA: wr(a, (u8)(v ^ (1 << b))); break;      // NOT1 m.b
        }
    }

    void exec(u8 op) {
        const u8 lo = op & 0x1F;
        // Grupos de ALU com A: colunas 4..9 nas linhas pares e 4..9 nas ímpares (x4..x9, x14..x19)
        if (lo >= 0x04 && lo <= 0x09 && (op >> 5) <= 5 && (op & 0xE0) != 0xC0) {
            static const int kOps[6] = {OR, AND, EOR, CMP, ADC, SBC};
            aluGroup(kOps[op >> 5], lo); return;
        }
        if (lo >= 0x14 && lo <= 0x19 && (op >> 5) <= 5) {
            static const int kOps[6] = {OR, AND, EOR, CMP, ADC, SBC};
            aluGroup(kOps[op >> 5], lo); return;
        }
        // TCALL n / SET1 / CLR1 / BBS / BBC
        if ((op & 0x0F) == 0x01) {
            const int n = op >> 4;
            push((u8)(PC >> 8)); push((u8)PC);
            const u16 v = (u16)(0xFFDE - 2 * n);
            u16 l = rd(v); PC = (u16)(l | rd((u16)(v + 1)) << 8);
            return;
        }
        if ((op & 0x0F) == 0x02) {
            const u16 a = eaDP();
            const u8 v = rd(a);
            const int b = op >> 5;
            wr(a, (op & 0x10) ? (u8)(v & ~(1 << b)) : (u8)(v | (1 << b)));
            return;
        }
        if ((op & 0x0F) == 0x03) {
            const u8 v = rd(eaDP());
            const int b = op >> 5;
            const bool set = (v >> b) & 1;
            branch((op & 0x10) ? !set : set);
            return;
        }
        switch (op) {
        case 0x00: return;                                                     // NOP
        case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x8A: case 0xAA: case 0xCA: case 0xEA: bitOp(op); return;
        // ---- deslocamentos
        case 0x0B: { u16 a = eaDP(); wr(a, asl(rd(a))); } return;
        case 0x0C: { u16 a = eaAbs(); wr(a, asl(rd(a))); } return;
        case 0x1B: { u16 a = eaDPX(); wr(a, asl(rd(a))); } return;
        case 0x1C: A = asl(A); return;
        case 0x2B: { u16 a = eaDP(); wr(a, rol(rd(a))); } return;
        case 0x2C: { u16 a = eaAbs(); wr(a, rol(rd(a))); } return;
        case 0x3B: { u16 a = eaDPX(); wr(a, rol(rd(a))); } return;
        case 0x3C: A = rol(A); return;
        case 0x4B: { u16 a = eaDP(); wr(a, lsr(rd(a))); } return;
        case 0x4C: { u16 a = eaAbs(); wr(a, lsr(rd(a))); } return;
        case 0x5B: { u16 a = eaDPX(); wr(a, lsr(rd(a))); } return;
        case 0x5C: A = lsr(A); return;
        case 0x6B: { u16 a = eaDP(); wr(a, ror(rd(a))); } return;
        case 0x6C: { u16 a = eaAbs(); wr(a, ror(rd(a))); } return;
        case 0x7B: { u16 a = eaDPX(); wr(a, ror(rd(a))); } return;
        case 0x7C: A = ror(A); return;
        // ---- INC / DEC
        case 0x8B: { u16 a = eaDP(); u8 v = (u8)(rd(a) - 1); setNZ(v); wr(a, v); } return;
        case 0x8C: { u16 a = eaAbs(); u8 v = (u8)(rd(a) - 1); setNZ(v); wr(a, v); } return;
        case 0x9B: { u16 a = eaDPX(); u8 v = (u8)(rd(a) - 1); setNZ(v); wr(a, v); } return;
        case 0x9C: A--; setNZ(A); return;
        case 0xAB: { u16 a = eaDP(); u8 v = (u8)(rd(a) + 1); setNZ(v); wr(a, v); } return;
        case 0xAC: { u16 a = eaAbs(); u8 v = (u8)(rd(a) + 1); setNZ(v); wr(a, v); } return;
        case 0xBB: { u16 a = eaDPX(); u8 v = (u8)(rd(a) + 1); setNZ(v); wr(a, v); } return;
        case 0xBC: A++; setNZ(A); return;
        case 0x1D: X--; setNZ(X); return;
        case 0x3D: X++; setNZ(X); return;
        case 0xDC: Y--; setNZ(Y); return;
        case 0xFC: Y++; setNZ(Y); return;
        // ---- TSET1 / TCLR1
        case 0x0E: { u16 a = eaAbs(); u8 v = rd(a); setNZ((u8)(A - v)); wr(a, (u8)(v | A)); } return;
        case 0x4E: { u16 a = eaAbs(); u8 v = rd(a); setNZ((u8)(A - v)); wr(a, (u8)(v & ~A)); } return;
        // ---- pilha
        case 0x0D: push(PSW); return;
        case 0x2D: push(A); return;
        case 0x4D: push(X); return;
        case 0x6D: push(Y); return;
        case 0x8E: PSW = pull(); return;
        case 0xAE: A = pull(); return;
        case 0xCE: X = pull(); return;
        case 0xEE: Y = pull(); return;
        // ---- desvios
        case 0x10: branch(!(PSW & fN)); return;
        case 0x30: branch(PSW & fN); return;
        case 0x50: branch(!(PSW & fV)); return;
        case 0x70: branch(PSW & fV); return;
        case 0x90: branch(!(PSW & fC)); return;
        case 0xB0: branch(PSW & fC); return;
        case 0xD0: branch(!(PSW & fZ)); return;
        case 0xF0: branch(PSW & fZ); return;
        case 0x2F: branch(true); return;
        case 0x2E: { u8 v = rd(eaDP()); branch(A != v); } return;               // CBNE d,r
        case 0xDE: { u8 v = rd(eaDPX()); branch(A != v); } return;              // CBNE d+X,r
        case 0x6E: { u16 a = eaDP(); u8 v = (u8)(rd(a) - 1); wr(a, v); branch(v != 0); } return;   // DBNZ d,r
        case 0xFE: Y--; branch(Y != 0); return;                                  // DBNZ Y,r
        // ---- saltos e chamadas
        case 0x5F: PC = fetch16(); return;                                       // JMP !a
        case 0x1F: { u16 a = (u16)(fetch16() + X); u16 l = rd(a); PC = (u16)(l | rd((u16)(a + 1)) << 8); } return;
        case 0x3F: { u16 a = fetch16(); push((u8)(PC >> 8)); push((u8)PC); PC = a; } return;   // CALL
        case 0x4F: { u8 u = fetch(); push((u8)(PC >> 8)); push((u8)PC); PC = (u16)(0xFF00 | u); } return;  // PCALL
        case 0x6F: { u16 l = pull(); PC = (u16)(l | pull() << 8); } return;     // RET
        case 0x7F: { PSW = pull(); u16 l = pull(); PC = (u16)(l | pull() << 8); } return;   // RETI
        case 0x0F: {                                                             // BRK
            push((u8)(PC >> 8)); push((u8)PC); push(PSW);
            PSW = (u8)((PSW | fB) & ~fI);
            u16 l = rd(0xFFDE); PC = (u16)(l | rd(0xFFDF) << 8);
        } return;
        // ---- flags
        case 0x20: PSW &= ~fP; return;
        case 0x40: PSW |= fP; return;
        case 0x60: PSW &= ~fC; return;
        case 0x80: PSW |= fC; return;
        case 0xA0: PSW |= fI; return;
        case 0xC0: PSW &= ~fI; return;
        case 0xE0: PSW &= ~(fV | fH); return;
        case 0xED: PSW ^= fC; return;
        // ---- comparações de X/Y
        case 0x1E: cmp(X, rd(eaAbs())); return;
        case 0x3E: cmp(X, rd(eaDP())); return;
        case 0xC8: cmp(X, fetch()); return;
        case 0x5E: cmp(Y, rd(eaAbs())); return;
        case 0x7E: cmp(Y, rd(eaDP())); return;
        case 0xAD: cmp(Y, fetch()); return;
        // ---- 16 bits
        case 0x1A: { u8 d = fetch(); u16 v = (u16)(rdDP16(d) - 1); wrDP(d, (u8)v); wrDP((u8)(d + 1), (u8)(v >> 8));
                     setF(fN, v & 0x8000); setF(fZ, v == 0); } return;           // DECW
        case 0x3A: { u8 d = fetch(); u16 v = (u16)(rdDP16(d) + 1); wrDP(d, (u8)v); wrDP((u8)(d + 1), (u8)(v >> 8));
                     setF(fN, v & 0x8000); setF(fZ, v == 0); } return;           // INCW
        case 0x5A: { u8 d = fetch(); u16 v = rdDP16(d); u16 ya = (u16)(Y << 8 | A); int r = ya - v;
                     setF(fC, r >= 0); setF(fN, r & 0x8000); setF(fZ, (u16)r == 0); } return;     // CMPW
        case 0x7A: { u8 d = fetch(); u16 v = rdDP16(d); u16 ya = (u16)(Y << 8 | A); int r = ya + v;
                     setF(fC, r > 0xFFFF); setF(fH, ((ya ^ v ^ r) & 0x1000) != 0);
                     setF(fV, (~(ya ^ v) & (ya ^ r) & 0x8000) != 0);
                     A = (u8)r; Y = (u8)(r >> 8); setF(fN, r & 0x8000); setF(fZ, (u16)r == 0); } return;   // ADDW
        case 0x9A: { u8 d = fetch(); u16 v = rdDP16(d); u16 ya = (u16)(Y << 8 | A); int r = ya - v;
                     setF(fC, r >= 0); setF(fH, ((ya ^ v ^ r) & 0x1000) == 0);
                     setF(fV, ((ya ^ v) & (ya ^ r) & 0x8000) != 0);
                     A = (u8)r; Y = (u8)(r >> 8); setF(fN, r & 0x8000); setF(fZ, (u16)r == 0); } return;   // SUBW
        case 0xBA: { u8 d = fetch(); A = rdDP(d); Y = rdDP((u8)(d + 1));
                     setF(fN, Y & 0x80); setF(fZ, (A | Y) == 0); } return;       // MOVW YA,d
        case 0xDA: { u8 d = fetch(); wrDP(d, A); wrDP((u8)(d + 1), Y); } return; // MOVW d,YA
        // ---- multiplicação / divisão / decimal
        case 0xCF: { u16 r = (u16)(Y * A); A = (u8)r; Y = (u8)(r >> 8); setNZ(Y); } return;    // MUL YA
        case 0x9E: {                                                                            // DIV YA,X
            const u32 ya = (u32)(Y << 8 | A);
            setF(fH, (Y & 15) >= (X & 15));
            setF(fV, Y >= X);
            if (Y < (X << 1)) { A = (u8)(ya / X); Y = (u8)(ya % X); }
            else { A = (u8)(255 - (ya - (X << 9)) / (256 - X)); Y = (u8)(X + (ya - (X << 9)) % (256 - X)); }
            setNZ(A);
        } return;
        case 0xDF:                                                                             // DAA
            if ((PSW & fC) || A > 0x99) { A += 0x60; PSW |= fC; }
            if ((PSW & fH) || (A & 15) > 9) A += 6;
            setNZ(A);
            return;
        case 0xBE:                                                                             // DAS
            if (!(PSW & fC) || A > 0x99) { A -= 0x60; PSW &= ~fC; }
            if (!(PSW & fH) || (A & 15) > 9) A -= 6;
            setNZ(A);
            return;
        case 0x9F: A = (u8)((A >> 4) | (A << 4)); setNZ(A); return;                          // XCN
        // ---- MOV para registradores
        case 0xE4: A = rd(eaDP()); setNZ(A); return;
        case 0xE5: A = rd(eaAbs()); setNZ(A); return;
        case 0xE6: A = rd(dp(X)); setNZ(A); return;
        case 0xE7: A = rd(eaIndX()); setNZ(A); return;
        case 0xE8: A = fetch(); setNZ(A); return;
        case 0xF4: A = rd(eaDPX()); setNZ(A); return;
        case 0xF5: A = rd(eaAbsX()); setNZ(A); return;
        case 0xF6: A = rd(eaAbsY()); setNZ(A); return;
        case 0xF7: A = rd(eaIndY()); setNZ(A); return;
        case 0xBF: A = rd(dp(X)); X++; setNZ(A); return;                                      // MOV A,(X)+
        case 0xCD: X = fetch(); setNZ(X); return;
        case 0xE9: X = rd(eaAbs()); setNZ(X); return;
        case 0xF8: X = rd(eaDP()); setNZ(X); return;
        case 0xF9: X = rd(eaDPY()); setNZ(X); return;
        case 0x8D: Y = fetch(); setNZ(Y); return;
        case 0xEB: Y = rd(eaDP()); setNZ(Y); return;
        case 0xEC: Y = rd(eaAbs()); setNZ(Y); return;
        case 0xFB: Y = rd(eaDPX()); setNZ(Y); return;
        case 0x5D: X = A; setNZ(X); return;
        case 0x7D: A = X; setNZ(A); return;
        case 0xDD: A = Y; setNZ(A); return;
        case 0xFD: Y = A; setNZ(Y); return;
        case 0x9D: X = SP; setNZ(X); return;
        case 0xBD: SP = X; return;
        // ---- MOV para a memória (o chip lê o destino antes de escrever)
        case 0xC4: { u16 a = eaDP(); rd(a); wr(a, A); } return;
        case 0xC5: { u16 a = eaAbs(); rd(a); wr(a, A); } return;
        case 0xC6: { u16 a = dp(X); rd(a); wr(a, A); } return;
        case 0xC7: { u16 a = eaIndX(); rd(a); wr(a, A); } return;
        case 0xD4: { u16 a = eaDPX(); rd(a); wr(a, A); } return;
        case 0xD5: { u16 a = eaAbsX(); rd(a); wr(a, A); } return;
        case 0xD6: { u16 a = eaAbsY(); rd(a); wr(a, A); } return;
        case 0xD7: { u16 a = eaIndY(); rd(a); wr(a, A); } return;
        case 0xAF: wr(dp(X), A); X++; return;                                                 // MOV (X)+,A
        case 0xC9: { u16 a = eaAbs(); rd(a); wr(a, X); } return;
        case 0xD8: { u16 a = eaDP(); rd(a); wr(a, X); } return;
        case 0xD9: { u16 a = eaDPY(); rd(a); wr(a, X); } return;
        case 0xCB: { u16 a = eaDP(); rd(a); wr(a, Y); } return;
        case 0xCC: { u16 a = eaAbs(); rd(a); wr(a, Y); } return;
        case 0xDB: { u16 a = eaDPX(); rd(a); wr(a, Y); } return;
        case 0xFA: { u8 s = rdDP(fetch()); wr(eaDP(), s); } return;                          // MOV dd,ds
        case 0x8F: { u8 i = fetch(); u16 a = eaDP(); rd(a); wr(a, i); } return;              // MOV d,#i
        // ---- parada
        case 0xEF: case 0xFF: halted = true; return;                                    // SLEEP / STOP
        }
    }
};

}  // namespace snes
