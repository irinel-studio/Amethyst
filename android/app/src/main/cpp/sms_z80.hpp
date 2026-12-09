#pragma once
// ============================================================================
//  sms_z80 - CPU Zilog Z80 própria (C++17), escrita do zero para o núcleo Master System / Game Gear.
//
//  Todas as instruções (inclusive as não documentadas: SLL, IXH/IXL, DDCB com cópia no registrador,
//  OUT (C),0 e prefixos repetidos), flags X/Y, contagem de T-states igual ao chip, interrupções
//  IM 0/1/2, NMI e o atraso de uma instrução depois do EI.
//
//  O barramento é um template (como no SNES): Bus precisa de
//    u8   read(u16 addr);          void write(u16 addr, u8 v);
//    u8   in(u16 port);            void out(u16 port, u8 v);
//    bool irq();                   // linha INT (nível: fica ativa até o jogo limpar a causa)
// ============================================================================
#include <cstdint>
#include <vector>

namespace sms {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s8 = int8_t;
using s16 = int16_t;
using s32 = int32_t;

template <class Bus>
class Z80 {
public:
    explicit Z80(Bus& b) : bus_(b) { init_tables(); reset(); }

    enum : u8 { FC = 0x01, FN = 0x02, FP = 0x04, FX = 0x08, FH = 0x10, FY = 0x20, FZ = 0x40, FS = 0x80 };

    // registradores (públicos para o save state e para os testes)
    u8 a = 0xFF, f = 0xFF, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0;
    u8 a2 = 0, f2 = 0, b2 = 0, c2 = 0, d2 = 0, e2 = 0, h2 = 0, l2 = 0;
    u16 ix = 0xFFFF, iy = 0xFFFF, sp = 0xFFFF, pc = 0, wz = 0;
    u8 i = 0, r = 0;
    bool iff1 = false, iff2 = false, halted = false;
    u8 im = 0;
    bool nmi_pending = false;
    bool ei_block = false;

    void reset() {
        a = f = 0xFF; b = c = d = e = h = l = 0;
        a2 = f2 = b2 = c2 = d2 = e2 = h2 = l2 = 0;
        ix = iy = sp = 0xFFFF; pc = 0; wz = 0; i = r = 0;
        iff1 = iff2 = halted = false; im = 0; nmi_pending = false; ei_block = false;
    }

    // Executa uma instrução (ou aceita uma interrupção) e devolve os T-states gastos.
    int step() {
        const bool allow_irq = !ei_block;
        ei_block = false;
        if (nmi_pending) {
            nmi_pending = false;
            halted = false;
            iff2 = iff1; iff1 = false;
            push16(pc);
            pc = 0x0066; wz = pc;
            r = (u8)((r & 0x80) | ((r + 1) & 0x7F));
            return 11;
        }
        if (allow_irq && iff1 && bus_.irq()) {
            halted = false;
            iff1 = iff2 = false;
            r = (u8)((r & 0x80) | ((r + 1) & 0x7F));
            if (im == 2) {
                push16(pc);
                const u16 vec = (u16)((i << 8) | 0xFF);
                pc = (u16)(bus_.read(vec) | (bus_.read((u16)(vec + 1)) << 8));
                wz = pc;
                return 19;
            }
            push16(pc);          // IM 0 (o barramento do Master System devolve RST 38h) e IM 1
            pc = 0x0038; wz = pc;
            return 13;
        }
        if (halted) {
            r = (u8)((r & 0x80) | ((r + 1) & 0x7F));
            return 4;
        }
        cyc_ = 0;
        pfx_ = 0;
        exec();
        return cyc_;
    }

    // ---- save state
    void serialize(std::vector<u8>& out) const {
        auto p8 = [&](u8 v) { out.push_back(v); };
        auto p16 = [&](u16 v) { out.push_back((u8)v); out.push_back((u8)(v >> 8)); };
        p8(a); p8(f); p8(b); p8(c); p8(d); p8(e); p8(h); p8(l);
        p8(a2); p8(f2); p8(b2); p8(c2); p8(d2); p8(e2); p8(h2); p8(l2);
        p16(ix); p16(iy); p16(sp); p16(pc); p16(wz);
        p8(i); p8(r); p8(iff1); p8(iff2); p8(halted); p8(im); p8(nmi_pending); p8(ei_block);
    }
    bool deserialize(const u8* dta, size_t len, size_t& pos) {
        if (pos + 40 > len) return false;
        auto g8 = [&]() { return dta[pos++]; };
        auto g16 = [&]() { u16 v = (u16)(dta[pos] | dta[pos + 1] << 8); pos += 2; return v; };
        a = g8(); f = g8(); b = g8(); c = g8(); d = g8(); e = g8(); h = g8(); l = g8();
        a2 = g8(); f2 = g8(); b2 = g8(); c2 = g8(); d2 = g8(); e2 = g8(); h2 = g8(); l2 = g8();
        ix = g16(); iy = g16(); sp = g16(); pc = g16(); wz = g16();
        i = g8(); r = g8(); iff1 = g8() != 0; iff2 = g8() != 0; halted = g8() != 0; im = g8(); nmi_pending = g8() != 0; ei_block = g8() != 0;
        return true;
    }

private:
    Bus& bus_;
    int cyc_ = 0;
    int pfx_ = 0;        // 0 = nenhum, 1 = DD (IX), 2 = FD (IY)
    u8 par_[256];

    void init_tables() {
        for (int v = 0; v < 256; ++v) {
            int n = 0;
            for (int k = 0; k < 8; ++k) n += (v >> k) & 1;
            par_[v] = (n & 1) ? 0 : FP;
        }
    }

    // ---------------- acesso
    u8 rd(u16 ad) { return bus_.read(ad); }
    void wr(u16 ad, u8 v) { bus_.write(ad, v); }
    u8 fetch() { return bus_.read(pc++); }
    u16 fetch16() { u8 lo = fetch(); u8 hi = fetch(); return (u16)(lo | hi << 8); }
    u16 rd16(u16 ad) { return (u16)(rd(ad) | rd((u16)(ad + 1)) << 8); }
    void wr16(u16 ad, u16 v) { wr(ad, (u8)v); wr((u16)(ad + 1), (u8)(v >> 8)); }
    void push16(u16 v) { sp--; wr(sp, (u8)(v >> 8)); sp--; wr(sp, (u8)v); }
    u16 pop16() { u16 v = rd16(sp); sp += 2; return v; }
    void incr() { r = (u8)((r & 0x80) | ((r + 1) & 0x7F)); }

    u16 BC() const { return (u16)(b << 8 | c); }
    u16 DE() const { return (u16)(d << 8 | e); }
    u16 HL() const { return (u16)(h << 8 | l); }
    void setBC(u16 v) { b = (u8)(v >> 8); c = (u8)v; }
    void setDE(u16 v) { d = (u8)(v >> 8); e = (u8)v; }
    void setHL(u16 v) { h = (u8)(v >> 8); l = (u8)v; }
    u16& ir() { return pfx_ == 2 ? iy : ix; }

    // HL ou IX/IY conforme o prefixo (para as instruções que usam o par "HL")
    u16 hl_p() { return pfx_ ? ir() : HL(); }
    void set_hl_p(u16 v) { if (pfx_) ir() = v; else setHL(v); }

    // registrador de 8 bits (índice 0..7 = B C D E H L (HL) A); com prefixo H/L viram IXH/IXL
    u8 get8(int n) {
        switch (n) {
            case 0: return b; case 1: return c; case 2: return d; case 3: return e;
            case 4: return pfx_ ? (u8)(ir() >> 8) : h;
            case 5: return pfx_ ? (u8)ir() : l;
            default: return a;
        }
    }
    void set8(int n, u8 v) {
        switch (n) {
            case 0: b = v; break; case 1: c = v; break; case 2: d = v; break; case 3: e = v; break;
            case 4: if (pfx_) ir() = (u16)((ir() & 0xFF) | v << 8); else h = v; break;
            case 5: if (pfx_) ir() = (u16)((ir() & 0xFF00) | v); else l = v; break;
            default: a = v; break;
        }
    }
    // versão "crua" (sem IXH/IXL), usada quando o outro operando é (IX+d)
    u8 get8raw(int n) {
        switch (n) { case 0: return b; case 1: return c; case 2: return d; case 3: return e; case 4: return h; case 5: return l; default: return a; }
    }
    void set8raw(int n, u8 v) {
        switch (n) { case 0: b = v; break; case 1: c = v; break; case 2: d = v; break; case 3: e = v; break; case 4: h = v; break; case 5: l = v; break; default: a = v; break; }
    }

    // par de 16 bits: 0 BC, 1 DE, 2 HL/IX/IY, 3 SP
    u16 rp(int p) { switch (p) { case 0: return BC(); case 1: return DE(); case 2: return hl_p(); default: return sp; } }
    void set_rp(int p, u16 v) { switch (p) { case 0: setBC(v); break; case 1: setDE(v); break; case 2: set_hl_p(v); break; default: sp = v; break; } }
    u16 rp2(int p) { switch (p) { case 0: return BC(); case 1: return DE(); case 2: return hl_p(); default: return (u16)(a << 8 | f); } }
    void set_rp2(int p, u16 v) { switch (p) { case 0: setBC(v); break; case 1: setDE(v); break; case 2: set_hl_p(v); break; default: a = (u8)(v >> 8); f = (u8)v; break; } }

    bool cond(int n) const {
        switch (n) {
            case 0: return !(f & FZ); case 1: return f & FZ;
            case 2: return !(f & FC); case 3: return f & FC;
            case 4: return !(f & FP); case 5: return f & FP;
            case 6: return !(f & FS); default: return f & FS;
        }
    }

    // ---------------- ALU
    void alu(int op, u8 v) {
        switch (op) {
            case 0: a = add8(a, v, 0); break;
            case 1: a = add8(a, v, f & FC); break;
            case 2: a = sub8(a, v, 0); break;
            case 3: a = sub8(a, v, f & FC); break;
            case 4: a &= v; f = (u8)((a & (FS | FY | FX)) | (a ? 0 : FZ) | FH | par_[a]); break;
            case 5: a ^= v; f = (u8)((a & (FS | FY | FX)) | (a ? 0 : FZ) | par_[a]); break;
            case 6: a |= v; f = (u8)((a & (FS | FY | FX)) | (a ? 0 : FZ) | par_[a]); break;
            default: { sub8(a, v, 0); f = (u8)((f & ~(FY | FX)) | (v & (FY | FX))); break; }
        }
    }
    u8 add8(u8 x, u8 y, int cy) {
        const int res = x + y + cy;
        const u8 r8 = (u8)res;
        f = (u8)((r8 & (FS | FY | FX)) | (r8 ? 0 : FZ) | ((x ^ y ^ r8) & FH) | ((~(x ^ y) & (x ^ r8) & 0x80) ? FP : 0) | (res >> 8 & 1));
        return r8;
    }
    u8 sub8(u8 x, u8 y, int cy) {
        const int res = x - y - cy;
        const u8 r8 = (u8)res;
        f = (u8)((r8 & (FS | FY | FX)) | (r8 ? 0 : FZ) | ((x ^ y ^ r8) & FH) | (((x ^ y) & (x ^ r8) & 0x80) ? FP : 0) | FN | (res < 0 ? FC : 0));
        return r8;
    }
    u8 inc8(u8 v) {
        const u8 r8 = (u8)(v + 1);
        f = (u8)((f & FC) | (r8 & (FS | FY | FX)) | (r8 ? 0 : FZ) | ((r8 & 0x0F) == 0 ? FH : 0) | (v == 0x7F ? FP : 0));
        return r8;
    }
    u8 dec8(u8 v) {
        const u8 r8 = (u8)(v - 1);
        f = (u8)((f & FC) | (r8 & (FS | FY | FX)) | (r8 ? 0 : FZ) | ((r8 & 0x0F) == 0x0F ? FH : 0) | (v == 0x80 ? FP : 0) | FN);
        return r8;
    }
    u16 add16(u16 x, u16 y) {
        const u32 res = (u32)x + y;
        f = (u8)((f & (FS | FZ | FP)) | ((res >> 8) & (FY | FX)) | (((x ^ y ^ res) >> 8) & FH) | (res >> 16 & 1));
        wz = (u16)(x + 1);
        return (u16)res;
    }
    u16 adc16(u16 x, u16 y) {
        const int cy = f & FC;
        const u32 res = (u32)x + y + cy;
        const u16 r16 = (u16)res;
        f = (u8)(((r16 >> 8) & (FS | FY | FX)) | (r16 ? 0 : FZ) | (((x ^ y ^ res) >> 8) & FH) |
                 ((~(x ^ y) & (x ^ r16) & 0x8000) ? FP : 0) | (res >> 16 & 1));
        wz = (u16)(x + 1);
        return r16;
    }
    u16 sbc16(u16 x, u16 y) {
        const int cy = f & FC;
        const u32 res = (u32)x - y - cy;
        const u16 r16 = (u16)res;
        f = (u8)(((r16 >> 8) & (FS | FY | FX)) | (r16 ? 0 : FZ) | (((x ^ y ^ res) >> 8) & FH) |
                 (((x ^ y) & (x ^ r16) & 0x8000) ? FP : 0) | FN | ((res >> 16) & 1));
        wz = (u16)(x + 1);
        return r16;
    }
    void daa() {
        u8 corr = 0;
        int cy = f & FC;
        if ((f & FH) || (a & 0x0F) > 9) corr |= 0x06;
        if (cy || a > 0x99) { corr |= 0x60; cy = 1; }
        const u8 old = a;
        if (f & FN) a = (u8)(a - corr); else a = (u8)(a + corr);
        f = (u8)((a & (FS | FY | FX)) | (a ? 0 : FZ) | par_[a] | (f & FN) | cy | ((old ^ a) & FH));
    }

    // rotações e deslocamentos do prefixo CB
    u8 rot(int op, u8 v) {
        int cy;
        u8 r8;
        switch (op) {
            case 0: cy = v >> 7; r8 = (u8)(v << 1 | cy); break;           // RLC
            case 1: cy = v & 1; r8 = (u8)(v >> 1 | cy << 7); break;       // RRC
            case 2: cy = v >> 7; r8 = (u8)(v << 1 | (f & FC)); break;     // RL
            case 3: cy = v & 1; r8 = (u8)(v >> 1 | (f & FC) << 7); break; // RR
            case 4: cy = v >> 7; r8 = (u8)(v << 1); break;                // SLA
            case 5: cy = v & 1; r8 = (u8)((v >> 1) | (v & 0x80)); break;  // SRA
            case 6: cy = v >> 7; r8 = (u8)(v << 1 | 1); break;            // SLL (não documentada)
            default: cy = v & 1; r8 = (u8)(v >> 1); break;                // SRL
        }
        f = (u8)((r8 & (FS | FY | FX)) | (r8 ? 0 : FZ) | par_[r8] | cy);
        return r8;
    }

    void do_bit(int n, u8 v, u8 xy) {
        const bool z = !(v & (1 << n));
        f = (u8)((f & FC) | FH | (xy & (FY | FX)) | (z ? (FZ | FP) : 0) | ((n == 7 && !z) ? FS : 0));
    }

    // ---------------- prefixo CB
    void exec_cb() {
        const u8 op = fetch();
        incr();
        const int x = op >> 6, y = (op >> 3) & 7, z = op & 7;
        if (z == 6) {
            const u16 ad = HL();
            u8 v = rd(ad);
            if (x == 1) { do_bit(y, v, (u8)(wz >> 8)); cyc_ += 12; return; }
            if (x == 0) v = rot(y, v); else if (x == 2) v &= (u8)~(1 << y); else v |= (u8)(1 << y);
            wr(ad, v);
            cyc_ += 15;
            return;
        }
        u8 v = get8raw(z);
        if (x == 1) { do_bit(y, v, v); cyc_ += 8; return; }
        if (x == 0) v = rot(y, v); else if (x == 2) v &= (u8)~(1 << y); else v |= (u8)(1 << y);
        set8raw(z, v);
        cyc_ += 8;
    }

    // DD CB d op / FD CB d op
    void exec_ddcb() {
        const s8 dsp = (s8)fetch();
        const u8 op = fetch();
        const u16 ad = (u16)(ir() + dsp);
        wz = ad;
        const int x = op >> 6, y = (op >> 3) & 7, z = op & 7;
        u8 v = rd(ad);
        if (x == 1) { do_bit(y, v, (u8)(ad >> 8)); cyc_ += 16; return; }
        if (x == 0) v = rot(y, v); else if (x == 2) v &= (u8)~(1 << y); else v |= (u8)(1 << y);
        wr(ad, v);
        if (z != 6) set8raw(z, v);   // forma não documentada: o resultado também vai para o registrador
        cyc_ += 19;   // + 4 do prefixo = 23
    }

    // ---------------- prefixo ED
    void block_io_flags(u8 val, u8 kk_base, bool dec_after) {
        (void)dec_after;
        const int k = val + kk_base;
        f = (u8)((b & (FS | FY | FX)) | (b ? 0 : FZ) | ((val & 0x80) ? FN : 0) | (k > 255 ? (FH | FC) : 0) | par_[(u8)((k & 7) ^ b)]);
    }

    void exec_ed() {
        const u8 op = fetch();
        incr();
        const int x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;
        if (x == 1) {
            switch (z) {
                case 0: {  // IN r,(C)
                    const u8 v = bus_.in(BC());
                    wz = (u16)(BC() + 1);
                    f = (u8)((f & FC) | (v & (FS | FY | FX)) | (v ? 0 : FZ) | par_[v]);
                    if (y != 6) set8raw(y, v);
                    cyc_ += 12; return;
                }
                case 1: {  // OUT (C),r
                    bus_.out(BC(), y == 6 ? 0 : get8raw(y));
                    wz = (u16)(BC() + 1);
                    cyc_ += 12; return;
                }
                case 2: {
                    const u16 hl = HL();
                    wz = (u16)(hl + 1);
                    setHL(q ? adc16(hl, rp_nopfx(p)) : sbc16(hl, rp_nopfx(p)));
                    cyc_ += 15; return;
                }
                case 3: {
                    const u16 nn = fetch16();
                    wz = (u16)(nn + 1);
                    if (q) set_rp_nopfx(p, rd16(nn)); else wr16(nn, rp_nopfx(p));
                    cyc_ += 20; return;
                }
                case 4: { const u8 t = a; a = 0; a = sub8(a, t, 0); cyc_ += 8; return; }   // NEG
                case 5: { iff1 = iff2; pc = pop16(); wz = pc; cyc_ += 14; return; }        // RETN / RETI
                case 6: { static const u8 modes[8] = {0, 0, 1, 2, 0, 0, 1, 2}; im = modes[y]; cyc_ += 8; return; }
                default:
                    switch (y) {
                        case 0: i = a; cyc_ += 9; return;
                        case 1: r = a; cyc_ += 9; return;
                        case 2: a = i; f = (u8)((f & FC) | (a & (FS | FY | FX)) | (a ? 0 : FZ) | (iff2 ? FP : 0)); cyc_ += 9; return;
                        case 3: a = r; f = (u8)((f & FC) | (a & (FS | FY | FX)) | (a ? 0 : FZ) | (iff2 ? FP : 0)); cyc_ += 9; return;
                        case 4: {  // RRD
                            const u8 m = rd(HL());
                            wr(HL(), (u8)((a << 4) | (m >> 4)));
                            a = (u8)((a & 0xF0) | (m & 0x0F));
                            wz = (u16)(HL() + 1);
                            f = (u8)((f & FC) | (a & (FS | FY | FX)) | (a ? 0 : FZ) | par_[a]);
                            cyc_ += 18; return;
                        }
                        case 5: {  // RLD
                            const u8 m = rd(HL());
                            wr(HL(), (u8)((m << 4) | (a & 0x0F)));
                            a = (u8)((a & 0xF0) | (m >> 4));
                            wz = (u16)(HL() + 1);
                            f = (u8)((f & FC) | (a & (FS | FY | FX)) | (a ? 0 : FZ) | par_[a]);
                            cyc_ += 18; return;
                        }
                        default: cyc_ += 8; return;
                    }
            }
        }
        if (x == 2 && z <= 3 && y >= 4) {
            const bool inc = !(y & 1), rep = y >= 6;
            bool again = false;
            switch (z) {
                case 0: {  // LDI/LDD/LDIR/LDDR
                    const u8 v = rd(HL());
                    wr(DE(), v);
                    setBC((u16)(BC() - 1));
                    setHL((u16)(HL() + (inc ? 1 : -1)));
                    setDE((u16)(DE() + (inc ? 1 : -1)));
                    const u8 n = (u8)(a + v);
                    f = (u8)((f & (FS | FZ | FC)) | (n & FX) | ((n & 2) ? FY : 0) | (BC() ? FP : 0));
                    again = rep && BC();
                    break;
                }
                case 1: {  // CPI/CPD/CPIR/CPDR
                    const u8 v = rd(HL());
                    const u8 res = (u8)(a - v);
                    const bool hf = ((a ^ v ^ res) & FH) != 0;
                    setBC((u16)(BC() - 1));
                    setHL((u16)(HL() + (inc ? 1 : -1)));
                    const u8 n = (u8)(res - (hf ? 1 : 0));
                    f = (u8)((f & FC) | (res & FS) | (res ? 0 : FZ) | (hf ? FH : 0) | FN | (BC() ? FP : 0) | (n & FX) | ((n & 2) ? FY : 0));
                    wz = (u16)(wz + (inc ? 1 : -1));
                    again = rep && BC() && res;
                    break;
                }
                case 2: {  // INI/IND/INIR/INDR
                    const u8 v = bus_.in(BC());
                    wz = (u16)(BC() + (inc ? 1 : -1));
                    wr(HL(), v);
                    b = (u8)(b - 1);
                    setHL((u16)(HL() + (inc ? 1 : -1)));
                    block_io_flags(v, (u8)((c + (inc ? 1 : -1)) & 0xFF), inc);
                    again = rep && b;
                    break;
                }
                default: {  // OUTI/OUTD/OTIR/OTDR
                    const u8 v = rd(HL());
                    b = (u8)(b - 1);
                    bus_.out(BC(), v);
                    wz = (u16)(BC() + (inc ? 1 : -1));
                    setHL((u16)(HL() + (inc ? 1 : -1)));
                    block_io_flags(v, l, inc);
                    again = rep && b;
                    break;
                }
            }
            if (again) { pc = (u16)(pc - 2); wz = (u16)(pc + 1); cyc_ += 21; } else cyc_ += 16;
            return;
        }
        cyc_ += 8;   // ED desconhecido = NOP de 8 ciclos
    }
    u16 rp_nopfx(int p) { switch (p) { case 0: return BC(); case 1: return DE(); case 2: return HL(); default: return sp; } }
    void set_rp_nopfx(int p, u16 v) { switch (p) { case 0: setBC(v); break; case 1: setDE(v); break; case 2: setHL(v); break; default: sp = v; break; } }

    // ---------------- instruções sem prefixo (e com DD/FD)
    void exec() {
        for (;;) {
            u8 op = fetch();
            incr();
            if (op == 0xDD || op == 0xFD) {   // prefixo de índice (um atrás do outro: vale o último)
                pfx_ = op == 0xDD ? 1 : 2;
                cyc_ += 4;
                continue;
            }
            exec_op(op);
            return;
        }
    }

    // endereço (IX+d) ou (HL): consome o deslocamento quando há prefixo
    u16 mem_addr(int& extra) {
        if (pfx_) {
            const s8 dsp = (s8)fetch();
            extra = 8;
            const u16 ad = (u16)(ir() + dsp);
            wz = ad;
            return ad;
        }
        extra = 0;
        return HL();
    }

    void exec_op(u8 op) {
        const int x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;
        switch (x) {
            case 0:
                switch (z) {
                    case 0:
                        switch (y) {
                            case 0: cyc_ += 4; return;
                            case 1: { u8 t = a; a = a2; a2 = t; t = f; f = f2; f2 = t; cyc_ += 4; return; }
                            case 2: { const s8 dsp = (s8)fetch(); b = (u8)(b - 1); if (b) { pc = (u16)(pc + dsp); wz = pc; cyc_ += 13; } else cyc_ += 8; return; }
                            case 3: { const s8 dsp = (s8)fetch(); pc = (u16)(pc + dsp); wz = pc; cyc_ += 12; return; }
                            default: { const s8 dsp = (s8)fetch(); if (cond(y - 4)) { pc = (u16)(pc + dsp); wz = pc; cyc_ += 12; } else cyc_ += 7; return; }
                        }
                    case 1:
                        if (!q) { set_rp(p, fetch16()); cyc_ += 10; }
                        else { set_hl_p(add16(hl_p(), rp(p))); cyc_ += 11; }
                        return;
                    case 2:
                        switch (y) {
                            case 0: wr(BC(), a); wz = (u16)(((BC() + 1) & 0xFF) | a << 8); cyc_ += 7; return;
                            case 1: a = rd(BC()); wz = (u16)(BC() + 1); cyc_ += 7; return;
                            case 2: wr(DE(), a); wz = (u16)(((DE() + 1) & 0xFF) | a << 8); cyc_ += 7; return;
                            case 3: a = rd(DE()); wz = (u16)(DE() + 1); cyc_ += 7; return;
                            case 4: { const u16 nn = fetch16(); wr16(nn, hl_p()); wz = (u16)(nn + 1); cyc_ += 16; return; }
                            case 5: { const u16 nn = fetch16(); set_hl_p(rd16(nn)); wz = (u16)(nn + 1); cyc_ += 16; return; }
                            case 6: { const u16 nn = fetch16(); wr(nn, a); wz = (u16)(((nn + 1) & 0xFF) | a << 8); cyc_ += 13; return; }
                            default: { const u16 nn = fetch16(); a = rd(nn); wz = (u16)(nn + 1); cyc_ += 13; return; }
                        }
                    case 3: set_rp(p, (u16)(rp(p) + (q ? -1 : 1))); cyc_ += 6; return;
                    case 4:
                    case 5: {
                        if (y == 6) {
                            int ex; const u16 ad = mem_addr(ex);
                            const u8 v = rd(ad);
                            wr(ad, z == 4 ? inc8(v) : dec8(v));
                            cyc_ += 11 + ex;   // INC (IX+d) = 4 + 11 + 8 = 23
                        } else {
                            const u8 v = get8(y);
                            set8(y, z == 4 ? inc8(v) : dec8(v));
                            cyc_ += 4;
                        }
                        return;
                    }
                    case 6:
                        if (y == 6) {
                            int ex; u16 ad;
                            if (pfx_) { const s8 dsp = (s8)fetch(); ad = (u16)(ir() + dsp); wz = ad; ex = 5; }
                            else { ad = HL(); ex = 0; }
                            const u8 n = fetch();
                            wr(ad, n);
                            cyc_ += 10 + ex;   // LD (IX+d),n = 4 + 10 + 5 = 19
                        } else { set8(y, fetch()); cyc_ += 7; }
                        return;
                    default:
                        switch (y) {
                            case 0: { const u8 cy = a >> 7; a = (u8)(a << 1 | cy); f = (u8)((f & (FS | FZ | FP)) | (a & (FY | FX)) | cy); break; }
                            case 1: { const u8 cy = a & 1; a = (u8)(a >> 1 | cy << 7); f = (u8)((f & (FS | FZ | FP)) | (a & (FY | FX)) | cy); break; }
                            case 2: { const u8 cy = a >> 7; a = (u8)(a << 1 | (f & FC)); f = (u8)((f & (FS | FZ | FP)) | (a & (FY | FX)) | cy); break; }
                            case 3: { const u8 cy = a & 1; a = (u8)(a >> 1 | (f & FC) << 7); f = (u8)((f & (FS | FZ | FP)) | (a & (FY | FX)) | cy); break; }
                            case 4: daa(); break;
                            case 5: a = (u8)~a; f = (u8)((f & (FS | FZ | FP | FC)) | (a & (FY | FX)) | FH | FN); break;
                            case 6: f = (u8)((f & (FS | FZ | FP)) | (a & (FY | FX)) | FC); break;
                            default: { const u8 oc = f & FC; f = (u8)((f & (FS | FZ | FP)) | (a & (FY | FX)) | (oc ? FH : 0) | (oc ? 0 : FC)); break; }
                        }
                        cyc_ += 4; return;
                }
            case 1:
                if (y == 6 && z == 6) { halted = true; cyc_ += 4; return; }
                if (y == 6) {                       // LD (HL),r  /  LD (IX+d),r  (r sem IXH/IXL)
                    int ex; const u16 ad = mem_addr(ex);
                    wr(ad, get8raw(z));
                    cyc_ += 7 + ex;
                    return;
                }
                if (z == 6) {                       // LD r,(HL)  /  LD r,(IX+d)
                    int ex; const u16 ad = mem_addr(ex);
                    set8raw(y, rd(ad));
                    cyc_ += 7 + ex;
                    return;
                }
                set8(y, get8(z));
                cyc_ += 4;
                return;
            case 2:
                if (z == 6) {
                    int ex; const u16 ad = mem_addr(ex);
                    alu(y, rd(ad));
                    cyc_ += 7 + ex;
                } else { alu(y, get8(z)); cyc_ += 4; }
                return;
            default:
                break;
        }
        // x == 3
        switch (z) {
            case 0:
                if (cond(y)) { pc = pop16(); wz = pc; cyc_ += 11; } else cyc_ += 5;
                return;
            case 1:
                if (!q) { set_rp2(p, pop16()); cyc_ += 10; return; }
                switch (p) {
                    case 0: pc = pop16(); wz = pc; cyc_ += 10; return;
                    case 1: {
                        u8 t = b; b = b2; b2 = t; t = c; c = c2; c2 = t; t = d; d = d2; d2 = t;
                        t = e; e = e2; e2 = t; t = h; h = h2; h2 = t; t = l; l = l2; l2 = t;
                        cyc_ += 4; return;
                    }
                    case 2: pc = hl_p(); cyc_ += 4; return;
                    default: sp = hl_p(); cyc_ += 6; return;
                }
            case 2: { const u16 nn = fetch16(); wz = nn; if (cond(y)) pc = nn; cyc_ += 10; return; }
            case 3:
                switch (y) {
                    case 0: pc = fetch16(); wz = pc; cyc_ += 10; return;
                    case 1: {
                        if (pfx_) { exec_ddcb(); return; }
                        exec_cb(); return;
                    }
                    case 2: { const u8 n = fetch(); bus_.out((u16)(a << 8 | n), a); wz = (u16)(((n + 1) & 0xFF) | a << 8); cyc_ += 11; return; }
                    case 3: { const u8 n = fetch(); const u16 port = (u16)(a << 8 | n); a = bus_.in(port); wz = (u16)(port + 1); cyc_ += 11; return; }
                    case 4: {
                        const u16 t = rd16(sp);
                        wr16(sp, hl_p());
                        set_hl_p(t); wz = t;
                        cyc_ += 19; return;
                    }
                    case 5: { const u16 t = DE(); setDE(HL()); setHL(t); cyc_ += 4; return; }
                    case 6: iff1 = iff2 = false; cyc_ += 4; return;
                    default: iff1 = iff2 = true; ei_block = true; cyc_ += 4; return;
                }
            case 4: { const u16 nn = fetch16(); wz = nn; if (cond(y)) { push16(pc); pc = nn; cyc_ += 17; } else cyc_ += 10; return; }
            case 5:
                if (!q) { push16(rp2(p)); cyc_ += 11; return; }
                if (p == 0) { const u16 nn = fetch16(); push16(pc); pc = nn; wz = nn; cyc_ += 17; return; }
                if (p == 2) { pfx_ = 0; exec_ed(); return; }   // ED ignora DD/FD que vieram antes
                cyc_ += 4; return;                              // (DD/FD já tratados em exec())
            case 6: alu(y, fetch()); cyc_ += 7; return;
            default: push16(pc); pc = (u16)(y * 8); wz = pc; cyc_ += 11; return;
        }
    }
};

}  // namespace sms
