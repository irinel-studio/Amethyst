#pragma once
// ============================================================================
//  snes_cpu - CPU WDC 65C816 (a do Super Nintendo), C++17
//
//  Modelo de template: Cpu65816<Bus> chama no barramento
//      u8   read(u32 addr24)            leitura (o barramento soma o tempo do acesso)
//      void write(u32 addr24, u8 v)     escrita
//      void idle()                      ciclo interno (sem acesso à memória)
//  Assim a mesma CPU roda no SNES e no teste de instruções (snes_cpu_test.cpp).
//
//  Cada instrução faz exatamente os acessos e ciclos internos do chip real (mesma contagem de
//  ciclos), incluindo os casos de "volta na página" do modo emulação (6502).
// ============================================================================
#include <cstdint>
#include <cstring>
#include <vector>

namespace snes {

using u8 = std::uint8_t;   using s8 = std::int8_t;
using u16 = std::uint16_t; using s16 = std::int16_t;
using u32 = std::uint32_t; using s32 = std::int32_t;
using u64 = std::uint64_t; using s64 = std::int64_t;

template <class Bus>
class Cpu65816 {
public:
    explicit Cpu65816(Bus& b) : bus(b) {}

    // Bits de P
    enum : u8 { fC = 0x01, fZ = 0x02, fI = 0x04, fD = 0x08, fX = 0x10, fM = 0x20, fV = 0x40, fN = 0x80 };

    // Registradores
    u16 A = 0, X = 0, Y = 0, S = 0x01FF, D = 0, PC = 0;
    u8  DBR = 0, PBR = 0, P = 0x34;
    bool E = true;

    // Estado de espera / interrupções (preenchido pelo sistema)
    bool wai = false;      // WAI: parado até uma interrupção
    bool stp = false;      // STP: parado até o reset
    bool nmi_line = false; // NMI pendente (borda já detectada pelo sistema)
    bool irq_line = false; // IRQ ativa (nível)

    Bus& bus;

    void reset() {
        E = true; P = 0x34; D = 0; DBR = 0; PBR = 0;
        S = 0x0100 | (S & 0xFF);
        X &= 0xFF; Y &= 0xFF;
        wai = stp = false; nmi_line = irq_line = false;
        PC = (u16)(rd(0xFFFC) | (rd(0xFFFD) << 8));
    }

    // Executa uma instrução (ou atende uma interrupção, ou passa um ciclo parado).
    void step() {
        if (stp) { bus.idle(); return; }
        if (wai) {
            if (!nmi_line && !irq_line) { bus.idle(); return; }
            wai = false;
            bus.idle(); bus.idle();
        }
        if (nmi_line) {
            nmi_line = false;
            interrupt(E ? 0xFFFA : 0xFFEA);
            return;
        }
        if (irq_line && !(P & fI)) {
            interrupt(E ? 0xFFFE : 0xFFEE);
            return;
        }
        exec(fetch());
    }

    // Estado salvo (save state)
    void serialize(std::vector<u8>& out) const {
        const u8 b[] = { (u8)A, (u8)(A >> 8), (u8)X, (u8)(X >> 8), (u8)Y, (u8)(Y >> 8), (u8)S, (u8)(S >> 8),
                         (u8)D, (u8)(D >> 8), (u8)PC, (u8)(PC >> 8), DBR, PBR, P,
                         (u8)((E ? 1 : 0) | (wai ? 2 : 0) | (stp ? 4 : 0) | (nmi_line ? 8 : 0) | (irq_line ? 16 : 0)) };
        out.insert(out.end(), b, b + sizeof(b));
    }
    bool deserialize(const u8* d, size_t len, size_t& pos) {
        if (pos + 16 > len) return false;
        const u8* b = d + pos; pos += 16;
        A = (u16)(b[0] | b[1] << 8); X = (u16)(b[2] | b[3] << 8); Y = (u16)(b[4] | b[5] << 8);
        S = (u16)(b[6] | b[7] << 8); D = (u16)(b[8] | b[9] << 8); PC = (u16)(b[10] | b[11] << 8);
        DBR = b[12]; PBR = b[13]; P = b[14];
        E = b[15] & 1; wai = b[15] & 2; stp = b[15] & 4; nmi_line = b[15] & 8; irq_line = b[15] & 16;
        return true;
    }

private:
    // ---------------------------------------------------------------- acesso
    u8   rd(u32 a) { return bus.read(a & 0xFFFFFF); }
    void wr(u32 a, u8 v) { bus.write(a & 0xFFFFFF, v); }
    void io() { bus.idle(); }

    u8 fetch() { u8 v = rd((u32)PBR << 16 | PC); PC++; return v; }
    u16 fetch16() { u16 l = fetch(); return (u16)(l | fetch() << 8); }

    bool m8() const { return P & fM; }
    bool x8() const { return P & fX; }

    // Página direta: no modo emulação com DL = 0, o endereço volta dentro da página (como no 6502).
    u8 rdDP(u32 off) {
        if (E && !(D & 0xFF)) return rd((D & 0xFF00) | (off & 0xFF));
        return rd((u16)(D + off));
    }
    void wrDP(u32 off, u8 v) {
        if (E && !(D & 0xFF)) { wr((D & 0xFF00) | (off & 0xFF), v); return; }
        wr((u16)(D + off), v);
    }
    u8 rdDPn(u32 off) { return rd((u16)(D + off)); }   // instruções novas do 65816: sem volta na página
    u8 rdBank(u32 a) { return rd(((u32)DBR << 16) + a); }
    void wrBank(u32 a, u8 v) { wr(((u32)DBR << 16) + a, v); }

    // Pilha. As instruções novas (PEA, PEI, PER, PHD, PLD, JSL, RTL, ...) usam o S de 16 bits mesmo no
    // modo emulação e só depois o S volta para a página 1 (variantes "N").
    void push(u8 v) { wr(S, v); if (E) S = (u16)(0x0100 | ((S - 1) & 0xFF)); else S--; }
    u8 pull() { if (E) S = (u16)(0x0100 | ((S + 1) & 0xFF)); else S++; return rd(S); }
    void pushN(u8 v) { wr(S, v); S--; }
    u8 pullN() { S++; return rd(S); }
    void fixStackE() { if (E) S = (u16)(0x0100 | (S & 0xFF)); }

    void io2() { if (D & 0xFF) io(); }                                   // DL != 0: +1 ciclo
    void io4(u16 a, u16 b) { if (!x8() || ((a ^ b) & 0xFF00)) io(); }    // índice de 16 bits ou cruzou página
    void io6(u16 a) { if (E && ((PC ^ a) & 0xFF00)) io(); }              // desvio no modo emulação cruzando página

    void setNZ8(u8 v) { P = (u8)((P & ~(fN | fZ)) | (v & 0x80) | (v ? 0 : fZ)); }
    void setNZ16(u16 v) { P = (u8)((P & ~(fN | fZ)) | ((v >> 8) & 0x80) | (v ? 0 : fZ)); }
    void setFlag(u8 f, bool on) { P = on ? (u8)(P | f) : (u8)(P & ~f); }

    void updateWidth() {
        if (E) P |= fM | fX;
        if (P & fX) { X &= 0xFF; Y &= 0xFF; }
    }

    void interrupt(u16 vector) {
        rd((u32)PBR << 16 | PC);   // dois ciclos de "busca" descartada
        io();
        if (!E) push(PBR);
        push((u8)(PC >> 8));
        push((u8)PC);
        push(E ? (u8)(P & ~0x10) : P);   // no modo emulação o bit B sai 0 em IRQ/NMI
        P = (u8)((P | fI) & ~fD);
        PBR = 0;
        u16 l = rd(vector);
        PC = (u16)(l | rd(vector + 1) << 8);
    }

    // ---------------------------------------------------------------- ALU
    // Operações de 8/16 bits sobre um valor W (o tamanho vem de M ou X).
    template <bool W16> u16 opADC(u16 data) {
        u32 a = A, r;
        const bool c = P & fC;
        if (!W16) {
            u32 al = a & 0xFF, d = data & 0xFF;
            if (!(P & fD)) {
                r = al + d + c;
            } else {
                r = (al & 0x0F) + (d & 0x0F) + c;
                if (r > 0x09) r += 0x06;
                const u32 c1 = r > 0x0F;
                r = (al & 0xF0) + (d & 0xF0) + (c1 << 4) + (r & 0x0F);
            }
            setFlag(fV, (~(al ^ d) & (al ^ r) & 0x80) != 0);
            if ((P & fD) && r > 0x9F) r += 0x60;
            setFlag(fC, r > 0xFF);
            A = (u16)((A & 0xFF00) | (r & 0xFF));
            setNZ8((u8)r);
            return A;
        } else {
            u32 d = data;
            if (!(P & fD)) {
                r = a + d + c;
            } else {
                r = (a & 0x000F) + (d & 0x000F) + c;
                if (r > 0x0009) r += 0x0006;
                u32 cc = r > 0x000F;
                r = (a & 0x00F0) + (d & 0x00F0) + (cc << 4) + (r & 0x000F);
                if (r > 0x009F) r += 0x0060;
                cc = r > 0x00FF;
                r = (a & 0x0F00) + (d & 0x0F00) + (cc << 8) + (r & 0x00FF);
                if (r > 0x09FF) r += 0x0600;
                cc = r > 0x0FFF;
                r = (a & 0xF000) + (d & 0xF000) + (cc << 12) + (r & 0x0FFF);
            }
            setFlag(fV, (~(a ^ d) & (a ^ r) & 0x8000) != 0);
            if ((P & fD) && r > 0x9FFF) r += 0x6000;
            setFlag(fC, r > 0xFFFF);
            A = (u16)r;
            setNZ16(A);
            return A;
        }
    }
    template <bool W16> u16 opSBC(u16 data) {
        s32 a = A, r;
        const bool c = P & fC;
        if (!W16) {
            s32 al = a & 0xFF, d = (~data) & 0xFF;
            if (!(P & fD)) {
                r = al + d + c;
            } else {
                r = (al & 0x0F) + (d & 0x0F) + c;
                if (r <= 0x0F) r -= 0x06;
                const s32 c1 = r > 0x0F;
                r = (al & 0xF0) + (d & 0xF0) + (c1 << 4) + (r & 0x0F);
            }
            setFlag(fV, (~(al ^ d) & (al ^ r) & 0x80) != 0);
            if ((P & fD) && r <= 0xFF) r -= 0x60;
            setFlag(fC, r > 0xFF);
            A = (u16)((A & 0xFF00) | (r & 0xFF));
            setNZ8((u8)r);
            return A;
        } else {
            s32 d = (~data) & 0xFFFF;
            if (!(P & fD)) {
                r = a + d + c;
            } else {
                r = (a & 0x000F) + (d & 0x000F) + c;
                if (r <= 0x000F) r -= 0x0006;
                s32 cc = r > 0x000F;
                r = (a & 0x00F0) + (d & 0x00F0) + (cc << 4) + (r & 0x000F);
                if (r <= 0x00FF) r -= 0x0060;
                cc = r > 0x00FF;
                r = (a & 0x0F00) + (d & 0x0F00) + (cc << 8) + (r & 0x00FF);
                if (r <= 0x0FFF) r -= 0x0600;
                cc = r > 0x0FFF;
                r = (a & 0xF000) + (d & 0xF000) + (cc << 12) + (r & 0x0FFF);
            }
            setFlag(fV, (~(a ^ d) & (a ^ r) & 0x8000) != 0);
            if ((P & fD) && r <= 0xFFFF) r -= 0x6000;
            setFlag(fC, r > 0xFFFF);
            A = (u16)r;
            setNZ16(A);
            return A;
        }
    }

    // Grupo de operações de leitura (a parte "ALU" de LDA/ORA/AND/...).
    enum ROp { R_ORA, R_AND, R_EOR, R_ADC, R_LDA, R_CMP, R_SBC, R_BIT, R_LDX, R_LDY, R_CPX, R_CPY, R_BITI };
    void doRead(int op, u16 v, bool w16) {
        switch (op) {
        case R_ORA: if (w16) { A |= v; setNZ16(A); } else { A = (u16)(A | (v & 0xFF)); setNZ8((u8)A); } break;
        case R_AND: if (w16) { A &= v; setNZ16(A); } else { A = (u16)(A & (0xFF00 | v)); setNZ8((u8)A); } break;
        case R_EOR: if (w16) { A ^= v; setNZ16(A); } else { A = (u16)(A ^ (v & 0xFF)); setNZ8((u8)A); } break;
        case R_ADC: if (w16) opADC<true>(v); else opADC<false>(v); break;
        case R_SBC: if (w16) opSBC<true>(v); else opSBC<false>(v); break;
        case R_LDA: if (w16) { A = v; setNZ16(A); } else { A = (u16)((A & 0xFF00) | (v & 0xFF)); setNZ8((u8)A); } break;
        case R_LDX: if (w16) { X = v; setNZ16(X); } else { X = v & 0xFF; setNZ8((u8)X); } break;
        case R_LDY: if (w16) { Y = v; setNZ16(Y); } else { Y = v & 0xFF; setNZ8((u8)Y); } break;
        case R_CMP: cmp(A, v, w16); break;
        case R_CPX: cmp(X, v, w16); break;
        case R_CPY: cmp(Y, v, w16); break;
        case R_BIT:
            if (w16) { setFlag(fZ, (A & v) == 0); setFlag(fV, v & 0x4000); setFlag(fN, v & 0x8000); }
            else { setFlag(fZ, (A & v & 0xFF) == 0); setFlag(fV, v & 0x40); setFlag(fN, v & 0x80); }
            break;
        case R_BITI:   // BIT #imediato: só o Z
            setFlag(fZ, w16 ? (A & v) == 0 : (A & v & 0xFF) == 0);
            break;
        }
    }
    void cmp(u16 r, u16 v, bool w16) {
        if (w16) { u32 t = (u32)r - v; setFlag(fC, r >= v); setNZ16((u16)t); }
        else { u8 a = (u8)r, b = (u8)v; setFlag(fC, a >= b); setNZ8((u8)(a - b)); }
    }
    // Largura de cada operação de leitura: A usa M, X/Y usam X.
    bool wideFor(int op) const {
        return (op == R_LDX || op == R_LDY || op == R_CPX || op == R_CPY) ? !x8() : !m8();
    }

    // Grupo de leitura-modificação-escrita (ASL/LSR/ROL/ROR/INC/DEC/TSB/TRB).
    enum MOp { M_ASL, M_ROL, M_LSR, M_ROR, M_INC, M_DEC, M_TSB, M_TRB };
    u16 doModify(int op, u16 v, bool w16) {
        const u16 msb = w16 ? 0x8000 : 0x80;
        const u16 mask = w16 ? 0xFFFF : 0xFF;
        u16 r = v;
        switch (op) {
        case M_ASL: setFlag(fC, v & msb); r = (u16)((v << 1) & mask); break;
        case M_ROL: { bool c = P & fC; setFlag(fC, v & msb); r = (u16)(((v << 1) | c) & mask); } break;
        case M_LSR: setFlag(fC, v & 1); r = (u16)(v >> 1); break;
        case M_ROR: { bool c = P & fC; setFlag(fC, v & 1); r = (u16)((v >> 1) | (c ? msb : 0)); } break;
        case M_INC: r = (u16)((v + 1) & mask); break;
        case M_DEC: r = (u16)((v - 1) & mask); break;
        case M_TSB: setFlag(fZ, (v & A & mask) == 0); return (u16)(v | (A & mask));
        case M_TRB: setFlag(fZ, (v & A & mask) == 0); return (u16)(v & ~A & mask);
        }
        if (w16) setNZ16(r); else setNZ8((u8)r);
        return r;
    }

    // ---------------------------------------------------------------- modos de endereçamento (leitura)
    // Cada um devolve o valor lido (8 ou 16 bits, conforme w16).
    u16 readImm(bool w16) { u16 v = fetch(); if (w16) v |= (u16)(fetch() << 8); return v; }
    u16 readBank16(u32 a, bool w16) { u16 v = rdBank(a); if (w16) v |= (u16)(rdBank(a + 1) << 8); return v; }
    u16 readLong16(u32 a, bool w16) { u16 v = rd(a); if (w16) v |= (u16)(rd(a + 1) << 8); return v; }
    u16 readDP16(u32 a, bool w16) { u16 v = rdDP(a); if (w16) v |= (u16)(rdDP(a + 1) << 8); return v; }

    u16 readAbs(bool w) { u16 a = fetch16(); return readBank16(a, w); }
    u16 readAbsIdx(u16 idx, bool w) { u16 a = fetch16(); io4(a, (u16)(a + idx)); return readBank16((u32)a + idx, w); }
    u16 readLong(bool w) { u32 a = fetch16(); a |= (u32)fetch() << 16; return readLong16(a, w); }
    u16 readLongX(bool w) { u32 a = fetch16(); a |= (u32)fetch() << 16; return readLong16(a + X, w); }
    u16 readDP(bool w) { u8 o = fetch(); io2(); return readDP16(o, w); }
    u16 readDPIdx(u16 idx, bool w) { u8 o = fetch(); io2(); io(); return readDP16((u32)o + idx, w); }
    u16 readInd(bool w) {       // (dp)
        u8 o = fetch(); io2();
        u16 p = rdDP(o); p |= (u16)(rdDP(o + 1) << 8);
        return readBank16(p, w);
    }
    u16 readIndX(bool w) {      // (dp,X)
        u8 o = fetch(); io2(); io();
        u16 p = rdDP((u32)o + X); p |= (u16)(rdDP((u32)o + X + 1) << 8);
        return readBank16(p, w);
    }
    u16 readIndY(bool w) {      // (dp),Y
        u8 o = fetch(); io2();
        u16 p = rdDP(o); p |= (u16)(rdDP(o + 1) << 8);
        io4(p, (u16)(p + Y));
        return readBank16((u32)p + Y, w);
    }
    u16 readIndL(bool w) {      // [dp]
        u8 o = fetch(); io2();
        u32 p = rdDPn(o); p |= (u32)rdDPn(o + 1) << 8; p |= (u32)rdDPn(o + 2) << 16;
        return readLong16(p, w);
    }
    u16 readIndLY(bool w) {     // [dp],Y
        u8 o = fetch(); io2();
        u32 p = rdDPn(o); p |= (u32)rdDPn(o + 1) << 8; p |= (u32)rdDPn(o + 2) << 16;
        return readLong16(p + Y, w);
    }
    u16 readSR(bool w) {        // sr,S
        u8 o = fetch(); io();
        u16 v = rd((u16)(S + o)); if (w) v |= (u16)(rd((u16)(S + o + 1)) << 8);
        return v;
    }
    u16 readSRY(bool w) {       // (sr,S),Y
        u8 o = fetch(); io();
        u16 p = rd((u16)(S + o)); p |= (u16)(rd((u16)(S + o + 1)) << 8);
        io();
        return readBank16((u32)p + Y, w);
    }

    // ---------------------------------------------------------------- escrita
    void writeBank16(u32 a, u16 v, bool w) { wrBank(a, (u8)v); if (w) wrBank(a + 1, (u8)(v >> 8)); }
    void writeLong16(u32 a, u16 v, bool w) { wr(a, (u8)v); if (w) wr(a + 1, (u8)(v >> 8)); }
    void writeDP16(u32 a, u16 v, bool w) { wrDP(a, (u8)v); if (w) wrDP(a + 1, (u8)(v >> 8)); }

    // Endereços efetivos para as escritas (o valor vem depois)
    enum Mode { AM_ABS, AM_ABSX, AM_ABSY, AM_LONG, AM_LONGX, AM_DP, AM_DPX, AM_DPY, AM_IND, AM_INDX, AM_INDY,
                AM_INDL, AM_INDLY, AM_SR, AM_SRY };
    void store(int mode, u16 v, bool w) {
        switch (mode) {
        case AM_ABS: { u16 a = fetch16(); writeBank16(a, v, w); } break;
        case AM_ABSX: { u16 a = fetch16(); io(); writeBank16((u32)a + X, v, w); } break;
        case AM_ABSY: { u16 a = fetch16(); io(); writeBank16((u32)a + Y, v, w); } break;
        case AM_LONG: { u32 a = fetch16(); a |= (u32)fetch() << 16; writeLong16(a, v, w); } break;
        case AM_LONGX: { u32 a = fetch16(); a |= (u32)fetch() << 16; writeLong16(a + X, v, w); } break;
        case AM_DP: { u8 o = fetch(); io2(); writeDP16(o, v, w); } break;
        case AM_DPX: { u8 o = fetch(); io2(); io(); writeDP16((u32)o + X, v, w); } break;
        case AM_DPY: { u8 o = fetch(); io2(); io(); writeDP16((u32)o + Y, v, w); } break;
        case AM_IND: {
            u8 o = fetch(); io2();
            u16 p = rdDP(o); p |= (u16)(rdDP(o + 1) << 8);
            writeBank16(p, v, w);
        } break;
        case AM_INDX: {
            u8 o = fetch(); io2(); io();
            u16 p = rdDP((u32)o + X); p |= (u16)(rdDP((u32)o + X + 1) << 8);
            writeBank16(p, v, w);
        } break;
        case AM_INDY: {
            u8 o = fetch(); io2();
            u16 p = rdDP(o); p |= (u16)(rdDP(o + 1) << 8);
            io();
            writeBank16((u32)p + Y, v, w);
        } break;
        case AM_INDL: {
            u8 o = fetch(); io2();
            u32 p = rdDPn(o); p |= (u32)rdDPn(o + 1) << 8; p |= (u32)rdDPn(o + 2) << 16;
            writeLong16(p, v, w);
        } break;
        case AM_INDLY: {
            u8 o = fetch(); io2();
            u32 p = rdDPn(o); p |= (u32)rdDPn(o + 1) << 8; p |= (u32)rdDPn(o + 2) << 16;
            writeLong16(p + Y, v, w);
        } break;
        case AM_SR: {
            u8 o = fetch(); io();
            wr((u16)(S + o), (u8)v); if (w) wr((u16)(S + o + 1), (u8)(v >> 8));
        } break;
        case AM_SRY: {
            u8 o = fetch(); io();
            u16 p = rd((u16)(S + o)); p |= (u16)(rd((u16)(S + o + 1)) << 8);
            io();
            writeBank16((u32)p + Y, v, w);
        } break;
        }
    }

    // Leitura genérica por modo (para a tabela de ALU)
    u16 load(int mode, bool w) {
        switch (mode) {
        case AM_ABS: return readAbs(w);
        case AM_ABSX: return readAbsIdx(X, w);
        case AM_ABSY: return readAbsIdx(Y, w);
        case AM_LONG: return readLong(w);
        case AM_LONGX: return readLongX(w);
        case AM_DP: return readDP(w);
        case AM_DPX: return readDPIdx(X, w);
        case AM_DPY: return readDPIdx(Y, w);
        case AM_IND: return readInd(w);
        case AM_INDX: return readIndX(w);
        case AM_INDY: return readIndY(w);
        case AM_INDL: return readIndL(w);
        case AM_INDLY: return readIndLY(w);
        case AM_SR: return readSR(w);
        case AM_SRY: return readSRY(w);
        }
        return 0;
    }

    // Leitura-modificação-escrita na memória
    void modifyAbs(int op, bool idxX) {
        const bool w = !m8();
        u16 a = fetch16();
        u32 ea = a;
        if (idxX) { io(); ea += X; }
        u16 v = rdBank(ea); if (w) v |= (u16)(rdBank(ea + 1) << 8);
        io();
        v = doModify(op, v, w);
        if (w) wrBank(ea + 1, (u8)(v >> 8));
        wrBank(ea, (u8)v);
    }
    void modifyDP(int op, bool idxX) {
        const bool w = !m8();
        u8 o = fetch(); io2();
        u32 ea = o;
        if (idxX) { io(); ea += X; }
        u16 v = rdDP(ea); if (w) v |= (u16)(rdDP(ea + 1) << 8);
        io();
        v = doModify(op, v, w);
        if (w) wrDP(ea + 1, (u8)(v >> 8));
        wrDP(ea, (u8)v);
    }
    void modifyA(int op) {
        io();
        if (m8()) A = (u16)((A & 0xFF00) | (doModify(op, A & 0xFF, false) & 0xFF));
        else A = doModify(op, A, true);
    }

    void branch(bool take) {
        s8 off = (s8)fetch();
        if (!take) return;
        u16 t = (u16)(PC + off);
        io6(t);
        io();
        PC = t;
    }

    // ---------------------------------------------------------------- execução
    void exec(u8 op) {
        // Instruções de ALU no padrão aaa bbb cc (cc = 01): ORA AND EOR ADC STA LDA CMP SBC
        switch (op) {
        // ---- ORA / AND / EOR / ADC / LDA / CMP / SBC (todas as variações de endereçamento)
#define ALU_GROUP(base, ROP)                                                     \
        case base + 0x01: doRead(ROP, load(AM_INDX, !m8()), !m8()); return;    \
        case base + 0x03: doRead(ROP, load(AM_SR, !m8()), !m8()); return;      \
        case base + 0x05: doRead(ROP, load(AM_DP, !m8()), !m8()); return;      \
        case base + 0x07: doRead(ROP, load(AM_INDL, !m8()), !m8()); return;    \
        case base + 0x09: doRead(ROP, readImm(!m8()), !m8()); return;          \
        case base + 0x0D: doRead(ROP, load(AM_ABS, !m8()), !m8()); return;     \
        case base + 0x0F: doRead(ROP, load(AM_LONG, !m8()), !m8()); return;    \
        case base + 0x11: doRead(ROP, load(AM_INDY, !m8()), !m8()); return;    \
        case base + 0x12: doRead(ROP, load(AM_IND, !m8()), !m8()); return;     \
        case base + 0x13: doRead(ROP, load(AM_SRY, !m8()), !m8()); return;     \
        case base + 0x15: doRead(ROP, load(AM_DPX, !m8()), !m8()); return;     \
        case base + 0x17: doRead(ROP, load(AM_INDLY, !m8()), !m8()); return;   \
        case base + 0x19: doRead(ROP, load(AM_ABSY, !m8()), !m8()); return;    \
        case base + 0x1D: doRead(ROP, load(AM_ABSX, !m8()), !m8()); return;    \
        case base + 0x1F: doRead(ROP, load(AM_LONGX, !m8()), !m8()); return;
        ALU_GROUP(0x00, R_ORA)
        ALU_GROUP(0x20, R_AND)
        ALU_GROUP(0x40, R_EOR)
        ALU_GROUP(0x60, R_ADC)
        ALU_GROUP(0xA0, R_LDA)
        ALU_GROUP(0xC0, R_CMP)
        ALU_GROUP(0xE0, R_SBC)
#undef ALU_GROUP

        // ---- STA
        case 0x81: store(AM_INDX, A, !m8()); return;
        case 0x83: store(AM_SR, A, !m8()); return;
        case 0x85: store(AM_DP, A, !m8()); return;
        case 0x87: store(AM_INDL, A, !m8()); return;
        case 0x8D: store(AM_ABS, A, !m8()); return;
        case 0x8F: store(AM_LONG, A, !m8()); return;
        case 0x91: store(AM_INDY, A, !m8()); return;
        case 0x92: store(AM_IND, A, !m8()); return;
        case 0x93: store(AM_SRY, A, !m8()); return;
        case 0x95: store(AM_DPX, A, !m8()); return;
        case 0x97: store(AM_INDLY, A, !m8()); return;
        case 0x99: store(AM_ABSY, A, !m8()); return;
        case 0x9D: store(AM_ABSX, A, !m8()); return;
        case 0x9F: store(AM_LONGX, A, !m8()); return;
        // ---- STX / STY / STZ
        case 0x86: store(AM_DP, X, !x8()); return;
        case 0x8E: store(AM_ABS, X, !x8()); return;
        case 0x96: store(AM_DPY, X, !x8()); return;
        case 0x84: store(AM_DP, Y, !x8()); return;
        case 0x8C: store(AM_ABS, Y, !x8()); return;
        case 0x94: store(AM_DPX, Y, !x8()); return;
        case 0x64: store(AM_DP, 0, !m8()); return;
        case 0x74: store(AM_DPX, 0, !m8()); return;
        case 0x9C: store(AM_ABS, 0, !m8()); return;
        case 0x9E: store(AM_ABSX, 0, !m8()); return;

        // ---- LDX / LDY / CPX / CPY
        case 0xA2: doRead(R_LDX, readImm(!x8()), !x8()); return;
        case 0xA6: doRead(R_LDX, load(AM_DP, !x8()), !x8()); return;
        case 0xAE: doRead(R_LDX, load(AM_ABS, !x8()), !x8()); return;
        case 0xB6: doRead(R_LDX, load(AM_DPY, !x8()), !x8()); return;
        case 0xBE: doRead(R_LDX, load(AM_ABSY, !x8()), !x8()); return;
        case 0xA0: doRead(R_LDY, readImm(!x8()), !x8()); return;
        case 0xA4: doRead(R_LDY, load(AM_DP, !x8()), !x8()); return;
        case 0xAC: doRead(R_LDY, load(AM_ABS, !x8()), !x8()); return;
        case 0xB4: doRead(R_LDY, load(AM_DPX, !x8()), !x8()); return;
        case 0xBC: doRead(R_LDY, load(AM_ABSX, !x8()), !x8()); return;
        case 0xE0: doRead(R_CPX, readImm(!x8()), !x8()); return;
        case 0xE4: doRead(R_CPX, load(AM_DP, !x8()), !x8()); return;
        case 0xEC: doRead(R_CPX, load(AM_ABS, !x8()), !x8()); return;
        case 0xC0: doRead(R_CPY, readImm(!x8()), !x8()); return;
        case 0xC4: doRead(R_CPY, load(AM_DP, !x8()), !x8()); return;
        case 0xCC: doRead(R_CPY, load(AM_ABS, !x8()), !x8()); return;

        // ---- BIT
        case 0x24: doRead(R_BIT, load(AM_DP, !m8()), !m8()); return;
        case 0x2C: doRead(R_BIT, load(AM_ABS, !m8()), !m8()); return;
        case 0x34: doRead(R_BIT, load(AM_DPX, !m8()), !m8()); return;
        case 0x3C: doRead(R_BIT, load(AM_ABSX, !m8()), !m8()); return;
        case 0x89: doRead(R_BITI, readImm(!m8()), !m8()); return;

        // ---- Deslocamentos, INC/DEC, TSB/TRB
        case 0x06: modifyDP(M_ASL, false); return;
        case 0x0E: modifyAbs(M_ASL, false); return;
        case 0x16: modifyDP(M_ASL, true); return;
        case 0x1E: modifyAbs(M_ASL, true); return;
        case 0x0A: modifyA(M_ASL); return;
        case 0x26: modifyDP(M_ROL, false); return;
        case 0x2E: modifyAbs(M_ROL, false); return;
        case 0x36: modifyDP(M_ROL, true); return;
        case 0x3E: modifyAbs(M_ROL, true); return;
        case 0x2A: modifyA(M_ROL); return;
        case 0x46: modifyDP(M_LSR, false); return;
        case 0x4E: modifyAbs(M_LSR, false); return;
        case 0x56: modifyDP(M_LSR, true); return;
        case 0x5E: modifyAbs(M_LSR, true); return;
        case 0x4A: modifyA(M_LSR); return;
        case 0x66: modifyDP(M_ROR, false); return;
        case 0x6E: modifyAbs(M_ROR, false); return;
        case 0x76: modifyDP(M_ROR, true); return;
        case 0x7E: modifyAbs(M_ROR, true); return;
        case 0x6A: modifyA(M_ROR); return;
        case 0xE6: modifyDP(M_INC, false); return;
        case 0xEE: modifyAbs(M_INC, false); return;
        case 0xF6: modifyDP(M_INC, true); return;
        case 0xFE: modifyAbs(M_INC, true); return;
        case 0x1A: modifyA(M_INC); return;
        case 0xC6: modifyDP(M_DEC, false); return;
        case 0xCE: modifyAbs(M_DEC, false); return;
        case 0xD6: modifyDP(M_DEC, true); return;
        case 0xDE: modifyAbs(M_DEC, true); return;
        case 0x3A: modifyA(M_DEC); return;
        case 0x04: modifyDP(M_TSB, false); return;
        case 0x0C: modifyAbs(M_TSB, false); return;
        case 0x14: modifyDP(M_TRB, false); return;
        case 0x1C: modifyAbs(M_TRB, false); return;

        case 0xE8: io(); if (x8()) { X = (X + 1) & 0xFF; setNZ8((u8)X); } else { X++; setNZ16(X); } return;
        case 0xC8: io(); if (x8()) { Y = (Y + 1) & 0xFF; setNZ8((u8)Y); } else { Y++; setNZ16(Y); } return;
        case 0xCA: io(); if (x8()) { X = (X - 1) & 0xFF; setNZ8((u8)X); } else { X--; setNZ16(X); } return;
        case 0x88: io(); if (x8()) { Y = (Y - 1) & 0xFF; setNZ8((u8)Y); } else { Y--; setNZ16(Y); } return;

        // ---- Desvios
        case 0x10: branch(!(P & fN)); return;
        case 0x30: branch(P & fN); return;
        case 0x50: branch(!(P & fV)); return;
        case 0x70: branch(P & fV); return;
        case 0x90: branch(!(P & fC)); return;
        case 0xB0: branch(P & fC); return;
        case 0xD0: branch(!(P & fZ)); return;
        case 0xF0: branch(P & fZ); return;
        case 0x80: branch(true); return;
        case 0x82: { u16 off = fetch16(); io(); PC = (u16)(PC + off); } return;   // BRL

        // ---- Saltos
        case 0x4C: PC = fetch16(); return;                                         // JMP abs
        case 0x5C: { u16 a = fetch16(); PBR = fetch(); PC = a; } return;          // JMP long
        case 0x6C: { u16 a = fetch16(); u16 l = rd(a); PC = (u16)(l | rd((u16)(a + 1)) << 8); } return; // JMP (abs)
        case 0x7C: {                                                               // JMP (abs,X)
            u16 a = fetch16(); io();
            u32 p = ((u32)PBR << 16) | (u16)(a + X);
            u16 l = rd(p); PC = (u16)(l | rd(((u32)PBR << 16) | (u16)(a + X + 1)) << 8);
        } return;
        case 0xDC: {                                                               // JML [abs]
            u16 a = fetch16();
            u16 l = rd(a); u16 h = rd((u16)(a + 1)); PBR = rd((u16)(a + 2));
            PC = (u16)(l | h << 8);
        } return;
        case 0x20: {                                                               // JSR abs
            u16 a = fetch16(); io();
            PC--;
            push((u8)(PC >> 8)); push((u8)PC);
            PC = a;
        } return;
        case 0xFC: {                                                               // JSR (abs,X)
            u8 lo = fetch();
            pushN((u8)(PC >> 8)); pushN((u8)PC);
            u8 hi = fetch();
            u16 a = (u16)(lo | hi << 8);
            io();
            u16 l = rd(((u32)PBR << 16) | (u16)(a + X));
            PC = (u16)(l | rd(((u32)PBR << 16) | (u16)(a + X + 1)) << 8);
            fixStackE();
        } return;
        case 0x22: {                                                               // JSL long
            u16 a = fetch16();
            pushN(PBR);
            io();
            u8 bank = fetch();
            PC--;
            pushN((u8)(PC >> 8)); pushN((u8)PC);
            PC = a; PBR = bank;
            fixStackE();
        } return;
        case 0x60: {                                                               // RTS
            io(); io();
            u16 l = pull(); PC = (u16)(l | pull() << 8);
            io(); PC++;
        } return;
        case 0x6B: {                                                               // RTL
            io(); io();
            u16 l = pullN(); u16 h = pullN(); PBR = pullN();
            PC = (u16)((l | h << 8) + 1);
            fixStackE();
        } return;
        case 0x40: {                                                               // RTI
            io(); io();
            P = pull();
            if (E) P |= fM | fX;
            updateWidth();
            u16 l = pull(); PC = (u16)(l | pull() << 8);
            if (!E) PBR = pull();
        } return;
        case 0x00: case 0x02: {                                                    // BRK / COP
            fetch();
            if (!E) push(PBR);
            push((u8)(PC >> 8)); push((u8)PC);
            push(P);
            P = (u8)((P | fI) & ~fD);
            PBR = 0;
            u16 v = (op == 0x00) ? (E ? 0xFFFE : 0xFFE6) : (E ? 0xFFF4 : 0xFFE4);
            u16 l = rd(v); PC = (u16)(l | rd(v + 1) << 8);
        } return;

        // ---- Pilha
        case 0x48: io(); if (!m8()) push((u8)(A >> 8)); push((u8)A); return;      // PHA
        case 0xDA: io(); if (!x8()) push((u8)(X >> 8)); push((u8)X); return;      // PHX
        case 0x5A: io(); if (!x8()) push((u8)(Y >> 8)); push((u8)Y); return;      // PHY
        case 0x08: io(); push(P); return;                                          // PHP
        case 0x8B: io(); push(DBR); return;                                        // PHB
        case 0x4B: io(); push(PBR); return;                                        // PHK
        case 0x0B: io(); pushN((u8)(D >> 8)); pushN((u8)D); fixStackE(); return;  // PHD
        case 0x68: io(); io();                                                     // PLA
            if (m8()) { A = (u16)((A & 0xFF00) | pull()); setNZ8((u8)A); }
            else { u16 l = pull(); A = (u16)(l | pull() << 8); setNZ16(A); }
            return;
        case 0xFA: io(); io();                                                     // PLX
            if (x8()) { X = pull(); setNZ8((u8)X); }
            else { u16 l = pull(); X = (u16)(l | pull() << 8); setNZ16(X); }
            return;
        case 0x7A: io(); io();                                                     // PLY
            if (x8()) { Y = pull(); setNZ8((u8)Y); }
            else { u16 l = pull(); Y = (u16)(l | pull() << 8); setNZ16(Y); }
            return;
        case 0x28: io(); io(); P = pull(); updateWidth(); return;                  // PLP
        case 0xAB: io(); io(); DBR = pullN(); setNZ8(DBR); fixStackE(); return;   // PLB
        case 0x2B: { io(); io(); u16 l = pullN(); D = (u16)(l | pullN() << 8); setNZ16(D); fixStackE(); } return; // PLD
        case 0xF4: { u16 v = fetch16(); pushN((u8)(v >> 8)); pushN((u8)v); fixStackE(); } return;   // PEA
        case 0xD4: {                                                               // PEI
            u8 o = fetch(); io2();
            u16 l = rdDPn(o); u16 v = (u16)(l | rdDPn(o + 1) << 8);
            pushN((u8)(v >> 8)); pushN((u8)v); fixStackE();
        } return;
        case 0x62: {                                                               // PER
            u16 off = fetch16(); io();
            u16 v = (u16)(PC + off);
            pushN((u8)(v >> 8)); pushN((u8)v); fixStackE();
        } return;

        // ---- Flags
        case 0x18: io(); P &= ~fC; return;
        case 0x38: io(); P |= fC; return;
        case 0x58: io(); P &= ~fI; return;
        case 0x78: io(); P |= fI; return;
        case 0xD8: io(); P &= ~fD; return;
        case 0xF8: io(); P |= fD; return;
        case 0xB8: io(); P &= ~fV; return;
        case 0xC2: { u8 v = fetch(); io(); P &= (u8)~v; updateWidth(); } return;  // REP
        case 0xE2: { u8 v = fetch(); io(); P |= v; updateWidth(); } return;       // SEP
        case 0xFB: {                                                               // XCE
            io();
            bool c = P & fC;
            setFlag(fC, E);
            E = c;
            if (E) { P |= fM | fX; S = (u16)(0x0100 | (S & 0xFF)); }
            updateWidth();
        } return;

        // ---- Transferências
        case 0xAA: io(); if (x8()) { X = A & 0xFF; setNZ8((u8)X); } else { X = A; setNZ16(X); } return;   // TAX
        case 0xA8: io(); if (x8()) { Y = A & 0xFF; setNZ8((u8)Y); } else { Y = A; setNZ16(Y); } return;   // TAY
        case 0x8A: io(); if (m8()) { A = (u16)((A & 0xFF00) | (X & 0xFF)); setNZ8((u8)A); } else { A = X; setNZ16(A); } return; // TXA
        case 0x98: io(); if (m8()) { A = (u16)((A & 0xFF00) | (Y & 0xFF)); setNZ8((u8)A); } else { A = Y; setNZ16(A); } return; // TYA
        case 0x9B: io(); if (x8()) { Y = X & 0xFF; setNZ8((u8)Y); } else { Y = X; setNZ16(Y); } return;   // TXY
        case 0xBB: io(); if (x8()) { X = Y & 0xFF; setNZ8((u8)X); } else { X = Y; setNZ16(X); } return;   // TYX
        case 0xBA: io(); if (x8()) { X = S & 0xFF; setNZ8((u8)X); } else { X = S; setNZ16(X); } return;   // TSX
        case 0x9A: io(); S = E ? (u16)(0x0100 | (X & 0xFF)) : X; return;                                   // TXS
        case 0x5B: io(); D = A; setNZ16(D); return;                                                         // TCD
        case 0x7B: io(); A = D; setNZ16(A); return;                                                         // TDC
        case 0x1B: io(); S = E ? (u16)(0x0100 | (A & 0xFF)) : A; return;                                   // TCS
        case 0x3B: io(); A = S; setNZ16(A); return;                                                         // TSC
        case 0xEB: io(); io(); A = (u16)((A >> 8) | (A << 8)); setNZ8((u8)A); return;                      // XBA

        // ---- Bloco
        case 0x54: case 0x44: {                                                    // MVN / MVP
            u8 dst = fetch(); u8 src = fetch();
            DBR = dst;
            u8 v = rd((u32)src << 16 | X);
            wr((u32)dst << 16 | Y, v);
            io(); io();
            if (op == 0x54) { X++; Y++; } else { X--; Y--; }
            if (x8()) { X &= 0xFF; Y &= 0xFF; }
            if (A-- != 0) PC = (u16)(PC - 3);
        } return;

        // ---- Diversos
        case 0xEA: io(); return;                                                   // NOP
        case 0x42: fetch(); return;                                                // WDM
        case 0xCB: io(); io(); io(); wai = true; return;                           // WAI
        case 0xDB: io(); io(); io(); stp = true; return;                           // STP
        }
    }
};

}  // namespace snes
