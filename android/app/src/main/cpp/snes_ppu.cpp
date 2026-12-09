// ============================================================================
//  snes_ppu - vídeo do Super Nintendo (linha por linha)
//
//  Cada linha é montada em duas telas (principal e secundária) com um valor "z" por pixel que diz
//  quem fica na frente, seguindo a tabela de prioridades de cada modo. Depois vêm as janelas,
//  o color math (soma/subtração, metade), o "preto forçado" e o brilho.
//  Modos 5 e 6 (alta resolução) e o pseudo hi-res juntam os pares de pixels (512 -> 256).
// ============================================================================
#include "snes_core.hpp"

#include <algorithm>

namespace snes {

namespace {
// Tamanhos dos sprites (largura, altura) para cada valor de OBSEL bits 5-7: [pequeno, grande]
const u8 kObjSize[8][2][2] = {
    {{8, 8}, {16, 16}}, {{8, 8}, {32, 32}}, {{8, 8}, {64, 64}}, {{16, 16}, {32, 32}},
    {{16, 16}, {64, 64}}, {{32, 32}, {64, 64}}, {{16, 32}, {32, 64}}, {{16, 32}, {32, 32}},
};
// Bits por pixel de cada BG em cada modo (0 = BG ausente)
const u8 kBpp[8][4] = {
    {2, 2, 2, 2}, {4, 4, 2, 0}, {4, 4, 0, 0}, {8, 4, 0, 0}, {8, 2, 0, 0}, {4, 2, 0, 0}, {4, 0, 0, 0}, {8, 0, 0, 0},
};
// Valores "z" (maior = na frente) por modo: BG1..BG4 (prioridade 0/1) e OBJ (prioridade 0..3)
struct ZTable { u8 bg[4][2]; u8 obj[4]; };
const ZTable kZ[8] = {
    {{{8, 11}, {7, 10}, {2, 5}, {1, 4}}, {3, 6, 9, 12}},           // modo 0
    {{{8, 11}, {7, 10}, {2, 5}, {0, 0}}, {3, 6, 9, 12}},           // modo 1 (BG3 alto: ver abaixo)
    {{{7, 11}, {5, 9}, {0, 0}, {0, 0}}, {6, 8, 10, 12}},           // modo 2
    {{{7, 11}, {5, 9}, {0, 0}, {0, 0}}, {6, 8, 10, 12}},           // modo 3
    {{{7, 11}, {5, 9}, {0, 0}, {0, 0}}, {6, 8, 10, 12}},           // modo 4
    {{{7, 11}, {5, 9}, {0, 0}, {0, 0}}, {6, 8, 10, 12}},           // modo 5
    {{{7, 11}, {0, 0}, {0, 0}, {0, 0}}, {6, 8, 10, 12}},           // modo 6
    {{{7, 7}, {5, 9}, {0, 0}, {0, 0}}, {6, 8, 10, 12}},            // modo 7 (BG2 = EXTBG)
};
inline int clip13(int n) { return (n & 0x2000) ? (n | ~0x3FF) : (n & 0x3FF); }
inline s16 sext13(u16 v) { return (s16)((s16)(v << 3) >> 3); }
}  // namespace

void Ppu::reset() {
    inidisp_ = 0x80; obsel_ = 0; bgmode_ = 0; mosaic_ = 0;
    std::memset(bgsc_, 0, sizeof(bgsc_)); std::memset(bgnba_, 0, sizeof(bgnba_));
    std::memset(bghofs_, 0, sizeof(bghofs_)); std::memset(bgvofs_, 0, sizeof(bgvofs_));
    bgofs_latch_ = bghofs_latch_ = m7_latch_ = 0;
    vmain_ = 0x80; vmaddr_ = 0; vram_prefetch_ = 0;
    m7sel_ = 0; m7a_ = m7b_ = m7c_ = m7d_ = m7x_ = m7y_ = m7hofs_ = m7vofs_ = 0;
    cgadd_ = 0; cg_hi_ = false; cg_latch_ = 0;
    oamadd_ = oamadd_reload_ = 0; oam_latch_ = 0; oam_prio_ = false;
    w12sel_ = w34sel_ = wobjsel_ = 0; std::memset(wh_, 0, sizeof(wh_)); wbglog_ = wobjlog_ = 0;
    tm_ = ts_ = tmw_ = tsw_ = cgwsel_ = cgadsub_ = 0; fixed_color_ = 0; setini_ = 0;
    hlatch_ = vlatch_ = 0; hflip_ = vflip_ = false; counters_latched_ = false;
    ppu1_mdr_ = ppu2_mdr_ = 0; range_over_ = time_over_ = false;
    vram.fill(0); cgram.fill(0); oam.fill(0);
}

void Ppu::frame_start() {
    range_over_ = time_over_ = false;
    interlace_field = !interlace_field;
}

void Ppu::latch_counters(int h, int v) {
    hlatch_ = (u16)h; vlatch_ = (u16)v;
    counters_latched_ = true;
}

// ---------------------------------------------------------------- VRAM
u16 Ppu::vram_remap() const {
    const u16 a = vmaddr_;
    switch ((vmain_ >> 2) & 3) {
    case 1: return (u16)((a & 0xFF00) | ((a & 0x001F) << 3) | ((a >> 5) & 7));
    case 2: return (u16)((a & 0xFE00) | ((a & 0x003F) << 3) | ((a >> 6) & 7));
    case 3: return (u16)((a & 0xFC00) | ((a & 0x007F) << 3) | ((a >> 7) & 7));
    }
    return a;
}
void Ppu::vram_increment() {
    static const u16 kStep[4] = {1, 32, 128, 128};
    vmaddr_ = (u16)(vmaddr_ + kStep[vmain_ & 3]);
}

u8 Ppu::read(u16 reg, u8 mdr) {
    switch (reg & 0xFF) {
    case 0x34: case 0x35: case 0x36: {
        const s32 r = (s32)m7a_ * (s8)(m7b_ >> 8);
        ppu1_mdr_ = (u8)(r >> (((reg & 0xFF) - 0x34) * 8));
        return ppu1_mdr_;
    }
    case 0x37: return mdr;   // o latch é feito pelo sistema
    case 0x38: {             // OAM
        u8 v;
        const u16 a = oamadd_ & 0x3FF;
        v = (a < 0x200) ? oam[a] : oam[0x200 | (a & 0x1F)];
        oamadd_ = (u16)((oamadd_ + 1) & 0x3FF);
        ppu1_mdr_ = v;
        return v;
    }
    case 0x39: {
        const u8 v = (u8)vram_prefetch_;
        if (!(vmain_ & 0x80)) { vram_prefetch_ = vram[vram_remap() & 0x7FFF]; vram_increment(); }
        ppu1_mdr_ = v;
        return v;
    }
    case 0x3A: {
        const u8 v = (u8)(vram_prefetch_ >> 8);
        if (vmain_ & 0x80) { vram_prefetch_ = vram[vram_remap() & 0x7FFF]; vram_increment(); }
        ppu1_mdr_ = v;
        return v;
    }
    case 0x3B: {
        u8 v;
        if (!cg_hi_) v = (u8)cgram[cgadd_];
        else { v = (u8)(((cgram[cgadd_] >> 8) & 0x7F) | (ppu2_mdr_ & 0x80)); cgadd_++; }
        cg_hi_ = !cg_hi_;
        ppu2_mdr_ = v;
        return v;
    }
    case 0x3C: {
        u8 v = hflip_ ? (u8)(((hlatch_ >> 8) & 1) | (ppu2_mdr_ & 0xFE)) : (u8)hlatch_;
        hflip_ = !hflip_;
        ppu2_mdr_ = v;
        return v;
    }
    case 0x3D: {
        u8 v = vflip_ ? (u8)(((vlatch_ >> 8) & 1) | (ppu2_mdr_ & 0xFE)) : (u8)vlatch_;
        vflip_ = !vflip_;
        ppu2_mdr_ = v;
        return v;
    }
    case 0x3E: {
        u8 v = (u8)((time_over_ ? 0x80 : 0) | (range_over_ ? 0x40 : 0) | (ppu1_mdr_ & 0x10) | 0x01);
        ppu1_mdr_ = v;
        return v;
    }
    case 0x3F: {
        u8 v = (u8)((interlace_field ? 0x80 : 0) | (counters_latched_ ? 0x40 : 0) | (ppu2_mdr_ & 0x20) |
                    (pal ? 0x10 : 0) | 0x03);
        counters_latched_ = false;
        hflip_ = vflip_ = false;
        ppu2_mdr_ = v;
        return v;
    }
    }
    return ppu1_mdr_;
}

void Ppu::write(u16 reg, u8 v) {
    switch (reg & 0xFF) {
    case 0x00:
        // Saindo do "force blank" na linha do VBlank o endereço da OAM é recarregado
        inidisp_ = v;
        break;
    case 0x01: obsel_ = v; break;
    case 0x02: oamadd_reload_ = (u16)((oamadd_reload_ & 0x100) | v); oamadd_ = (u16)((oamadd_reload_ << 1) & 0x3FF); break;
    case 0x03:
        oamadd_reload_ = (u16)((oamadd_reload_ & 0xFF) | ((v & 1) << 8));
        oam_prio_ = v & 0x80;
        oamadd_ = (u16)((oamadd_reload_ << 1) & 0x3FF);
        break;
    case 0x04: {
        const u16 a = oamadd_ & 0x3FF;
        if (a < 0x200) {
            if (!(a & 1)) oam_latch_ = v;
            else { oam[a - 1] = oam_latch_; oam[a] = v; }
        } else {
            oam[0x200 | (a & 0x1F)] = v;
        }
        oamadd_ = (u16)((oamadd_ + 1) & 0x3FF);
    } break;
    case 0x05: bgmode_ = v; break;
    case 0x06: mosaic_ = v; break;
    case 0x07: case 0x08: case 0x09: case 0x0A: bgsc_[(reg & 0xFF) - 0x07] = v; break;
    case 0x0B: bgnba_[0] = v; break;
    case 0x0C: bgnba_[1] = v; break;
    case 0x0D: case 0x0F: case 0x11: case 0x13: {
        const int bg = ((reg & 0xFF) - 0x0D) >> 1;
        if (bg == 0) { m7hofs_ = sext13((u16)((v << 8) | m7_latch_)); m7_latch_ = v; }
        bghofs_[bg] = (u16)(((v << 8) | (bgofs_latch_ & ~7) | (bghofs_latch_ & 7)) & 0x3FF);
        bgofs_latch_ = v; bghofs_latch_ = v;
    } break;
    case 0x0E: case 0x10: case 0x12: case 0x14: {
        const int bg = ((reg & 0xFF) - 0x0E) >> 1;
        if (bg == 0) { m7vofs_ = sext13((u16)((v << 8) | m7_latch_)); m7_latch_ = v; }
        bgvofs_[bg] = (u16)(((v << 8) | bgofs_latch_) & 0x3FF);
        bgofs_latch_ = v;
    } break;
    case 0x15: vmain_ = v; break;
    case 0x16: vmaddr_ = (u16)((vmaddr_ & 0xFF00) | v); vram_prefetch_ = vram[vram_remap() & 0x7FFF]; break;
    case 0x17: vmaddr_ = (u16)((vmaddr_ & 0x00FF) | (v << 8)); vram_prefetch_ = vram[vram_remap() & 0x7FFF]; break;
    case 0x18: {
        if (vram_writable) { u16& w = vram[vram_remap() & 0x7FFF]; w = (u16)((w & 0xFF00) | v); }
        if (!(vmain_ & 0x80)) vram_increment();
    } break;
    case 0x19: {
        if (vram_writable) { u16& w = vram[vram_remap() & 0x7FFF]; w = (u16)((w & 0x00FF) | (v << 8)); }
        if (vmain_ & 0x80) vram_increment();
    } break;
    case 0x1A: m7sel_ = v; break;
    case 0x1B: m7a_ = (s16)((v << 8) | m7_latch_); m7_latch_ = v; break;
    case 0x1C: m7b_ = (s16)((v << 8) | m7_latch_); m7_latch_ = v; break;
    case 0x1D: m7c_ = (s16)((v << 8) | m7_latch_); m7_latch_ = v; break;
    case 0x1E: m7d_ = (s16)((v << 8) | m7_latch_); m7_latch_ = v; break;
    case 0x1F: m7x_ = sext13((u16)((v << 8) | m7_latch_)); m7_latch_ = v; break;
    case 0x20: m7y_ = sext13((u16)((v << 8) | m7_latch_)); m7_latch_ = v; break;
    case 0x21: cgadd_ = v; cg_hi_ = false; break;
    case 0x22:
        if (!cg_hi_) cg_latch_ = v;
        else { cgram[cgadd_] = (u16)(((v & 0x7F) << 8) | cg_latch_); cgadd_++; }
        cg_hi_ = !cg_hi_;
        break;
    case 0x23: w12sel_ = v; break;
    case 0x24: w34sel_ = v; break;
    case 0x25: wobjsel_ = v; break;
    case 0x26: wh_[0] = v; break;
    case 0x27: wh_[1] = v; break;
    case 0x28: wh_[2] = v; break;
    case 0x29: wh_[3] = v; break;
    case 0x2A: wbglog_ = v; break;
    case 0x2B: wobjlog_ = v; break;
    case 0x2C: tm_ = v; break;
    case 0x2D: ts_ = v; break;
    case 0x2E: tmw_ = v; break;
    case 0x2F: tsw_ = v; break;
    case 0x30: cgwsel_ = v; break;
    case 0x31: cgadsub_ = v; break;
    case 0x32: {
        const u16 c = v & 0x1F;
        if (v & 0x20) fixed_color_ = (u16)((fixed_color_ & ~0x001F) | c);
        if (v & 0x40) fixed_color_ = (u16)((fixed_color_ & ~0x03E0) | (c << 5));
        if (v & 0x80) fixed_color_ = (u16)((fixed_color_ & ~0x7C00) | (c << 10));
    } break;
    case 0x33: setini_ = v; break;
    }
}

void Ppu::reload_oam_address() {
    oamadd_ = (u16)((oamadd_reload_ << 1) & 0x3FF);
}

// ---------------------------------------------------------------- janelas
// sel = 4 bits (W1 inverte, W1 liga, W2 inverte, W2 liga); log = 2 bits (OR, AND, XOR, XNOR)
void Ppu::build_window(int sel, int log, u8* mask) {
    const bool w1 = sel & 2, w2 = sel & 8;
    if (!w1 && !w2) { std::memset(mask, 0, 256); return; }
    const bool i1 = sel & 1, i2 = sel & 4;
    for (int x = 0; x < 256; ++x) {
        const bool in1 = ((x >= wh_[0] && x <= wh_[1]) != i1);
        const bool in2 = ((x >= wh_[2] && x <= wh_[3]) != i2);
        bool r;
        if (w1 && !w2) r = in1;
        else if (!w1 && w2) r = in2;
        else {
            switch (log & 3) {
            case 0: r = in1 || in2; break;
            case 1: r = in1 && in2; break;
            case 2: r = in1 != in2; break;
            default: r = in1 == in2; break;
            }
        }
        mask[x] = r;
    }
}

// layer: 0..3 = BG1..BG4, 4 = OBJ, 5 = cor (color math)
void Ppu::win_layer(int layer, u8* mask) {
    int sel, log;
    switch (layer) {
    case 0: sel = w12sel_ & 15; log = wbglog_; break;
    case 1: sel = w12sel_ >> 4; log = wbglog_ >> 2; break;
    case 2: sel = w34sel_ & 15; log = wbglog_ >> 4; break;
    case 3: sel = w34sel_ >> 4; log = wbglog_ >> 6; break;
    case 4: sel = wobjsel_ & 15; log = wobjlog_; break;
    default: sel = wobjsel_ >> 4; log = wobjlog_ >> 2; break;
    }
    build_window(sel, log, mask);
}

// ---------------------------------------------------------------- BGs
u16 Ppu::palette_bg(int bg, int pal, int bpp, u8 idx) const {
    if (bpp == 8) return cgram[idx];
    if (bpp == 4) return cgram[(pal << 4) | idx];
    const int base = ((bgmode_ & 7) == 0) ? bg * 32 : 0;
    return cgram[base + (pal << 2) + idx];
}

// Desenha uma linha de um BG em mosaico de tiles (modos 0 a 6).
// phase: -1 = normal (256 pixels); 0/1 = alta resolução (pixels pares/ímpares de 512)
void Ppu::draw_bg(int bg, int y, int bpp, Layer& L, int zlo, int zhi, bool opt, int phase) {
    const int mode = bgmode_ & 7;
    const bool hires = phase >= 0;
    const bool big = bgmode_ & (0x10 << bg);
    const int tw = (big || hires) ? 16 : 8;
    const int th = big ? 16 : 8;
    const u16 sc = bgsc_[bg];
    const u16 map_base = (u16)((sc & 0xFC) << 8);
    const bool w64 = sc & 1, h64 = sc & 2;
    const u16 chr_base = (u16)(((bgnba_[bg >> 1] >> ((bg & 1) * 4)) & 15) << 12);
    const int words_per_tile = bpp * 4;
    const bool direct = (bpp == 8) && (cgwsel_ & 1);

    int msize = (mosaic_ & (1 << bg)) ? ((mosaic_ >> 4) + 1) : 1;
    int my = y;
    if (msize > 1) my = y - ((y - 1) % msize);
    if (field_ >= 0) my = my * 2 + field_;

    const int hofs0 = bghofs_[bg], vofs0 = bgvofs_[bg];

    // Offset-per-tile: BG3 guarda deslocamentos por coluna (modos 2, 4, 6)
    const u16 sc3 = bgsc_[2];
    const u16 map3 = (u16)((sc3 & 0xFC) << 8);
    const int h3 = bghofs_[2], v3 = bgvofs_[2];
    auto opt_entry = [&](int col, int row_add) -> u16 {
        // Entrada do mapa do BG3 na coluna col (em tiles de 8) e linha v3/8 (+row_add)
        int tx = ((col << 3) + (h3 & ~7)) >> 3;
        int ty = ((v3 >> 3) + row_add);
        tx &= (sc3 & 1) ? 63 : 31;
        ty &= (sc3 & 2) ? 63 : 31;
        u16 a = (u16)(map3 + ((ty & 31) << 5) + (tx & 31));
        if (tx & 32) a = (u16)(a + 0x400);
        if (ty & 32) a = (u16)(a + ((sc3 & 1) ? 0x800 : 0x400));
        return vram[a & 0x7FFF];
    };
    const u16 opt_bit = (u16)(0x2000 << bg);

    u16 last_entry = 0xFFFF; int last_row = -1;
    u8 row_px[16]{};
    int px_start = 0;
    for (int x = 0; x < 256; ++x) {
        int sx = hires ? (x * 2 + phase) : x;
        int mx = sx;
        if (msize > 1) mx = sx - (sx % (hires ? msize * 2 : msize));
        int hofs = hofs0, vofs = vofs0;
        if (opt) {
            const int col = ((hires ? mx : mx) + (hofs0 & 7)) >> 3;
            if (col > 0) {
                if (mode == 4) {
                    const u16 e = opt_entry(col - 1, 0);
                    if (e & opt_bit) {
                        if (e & 0x8000) vofs = e & 0x3FF;
                        else hofs = (hofs0 & 7) | (e & 0x3F8);
                    }
                } else {
                    const u16 eh = opt_entry(col - 1, 0);
                    const u16 ev = opt_entry(col - 1, 1);
                    if (eh & opt_bit) hofs = (hofs0 & 7) | (eh & 0x3F8);
                    if (ev & opt_bit) vofs = ev & 0x3FF;
                }
            }
        }
        const int px = (hires ? (mx + (hofs << 1)) : (mx + hofs)) & (w64 ? (tw * 64 - 1) : (tw * 32 - 1));
        const int py = (my + vofs) & (h64 ? (th * 64 - 1) : (th * 32 - 1));
        const int tx = px / tw, ty = py / th;
        u16 a = (u16)(map_base + ((ty & 31) << 5) + (tx & 31));
        if (tx & 32) a = (u16)(a + 0x400);
        if (ty & 32) a = (u16)(a + (w64 ? 0x800 : 0x400));
        const u16 e = vram[a & 0x7FFF];
        int fy = py % th;
        if (e & 0x8000) fy = th - 1 - fy;
        // decodifica a linha de 8 (ou 16) pixels do tile quando ele muda
        const int tile_row_key = (fy << 0);
        if (e != last_entry || tile_row_key != last_row || ((px / 8) & 1) != px_start) {
            last_entry = e; last_row = tile_row_key; px_start = (px / 8) & 1;
            int ch = e & 0x3FF;
            int fx_half = (px % tw) >= 8 ? 1 : 0;
            if (e & 0x4000) fx_half = (tw == 16) ? 1 - fx_half : 0;
            if (tw == 16) ch += fx_half;
            if (th == 16 && fy >= 8) ch += 16;
            const int r = fy & 7;
            const u16 base = (u16)(chr_base + ((ch & 0x3FF) * words_per_tile));
            u16 p01 = vram[(base + r) & 0x7FFF], p23 = 0, p45 = 0, p67 = 0;
            if (bpp >= 4) p23 = vram[(base + 8 + r) & 0x7FFF];
            if (bpp == 8) { p45 = vram[(base + 16 + r) & 0x7FFF]; p67 = vram[(base + 24 + r) & 0x7FFF]; }
            for (int i = 0; i < 8; ++i) {
                const int b = 7 - i;
                u8 c = (u8)(((p01 >> b) & 1) | (((p01 >> (b + 8)) & 1) << 1));
                if (bpp >= 4) c |= (u8)((((p23 >> b) & 1) << 2) | (((p23 >> (b + 8)) & 1) << 3));
                if (bpp == 8) c |= (u8)((((p45 >> b) & 1) << 4) | (((p45 >> (b + 8)) & 1) << 5) |
                                        (((p67 >> b) & 1) << 6) | (((p67 >> (b + 8)) & 1) << 7));
                row_px[i] = c;
            }
        }
        int fx = px & 7;
        if (e & 0x4000) fx = 7 - fx;
        const u8 idx = row_px[fx];
        if (!idx) continue;
        const int z = (e & 0x2000) ? zhi : zlo;
        if (z <= L.z[x]) continue;
        const int pal = (e >> 10) & 7;
        u16 col;
        if (direct) {
            col = (u16)((((idx & 7) << 2) | ((pal & 1) << 1)) |
                        (((((idx >> 3) & 7) << 2) | (pal & 2)) << 5) |
                        (((((idx >> 6) & 3) << 3) | ((pal & 4))) << 10));
        } else {
            col = palette_bg(bg, pal, bpp, idx);
        }
        L.col[x] = col; L.z[x] = (u8)z;
    }
}

void Ppu::draw_bg_mode7(int y, Layer& L, int z1, int z2lo, int z2hi, bool bg1, bool bg2) {
    const int a = m7a_, b = m7b_, c = m7c_, d = m7d_;
    const int x0 = m7x_, y0 = m7y_;
    const int hofs = m7hofs_, vofs = m7vofs_;
    const bool direct = cgwsel_ & 1;
    int msize1 = (mosaic_ & 1) ? ((mosaic_ >> 4) + 1) : 1;
    int msize2 = (mosaic_ & 2) ? ((mosaic_ >> 4) + 1) : 1;
    int sy = y;
    if (msize1 > 1) sy = y - ((y - 1) % msize1);
    if (m7sel_ & 2) sy = 255 - sy;
    const int hc = clip13(hofs - x0), vc = clip13(vofs - y0);
    const int bx = ((a * hc) & ~63) + ((b * vc) & ~63) + ((b * sy) & ~63) + (x0 << 8);
    const int by = ((c * hc) & ~63) + ((d * vc) & ~63) + ((d * sy) & ~63) + (y0 << 8);
    const int rep = m7sel_ >> 6;
    for (int x = 0; x < 256; ++x) {
        int sx = x;
        if (msize1 > 1) sx = x - (x % msize1);
        if (m7sel_ & 1) sx = 255 - sx;
        const int px = (bx + a * sx) >> 8;
        const int py = (by + c * sx) >> 8;
        u8 pix;
        if (((px | py) & ~0x3FF) && rep >= 2) {
            if (rep == 2) continue;   // fora do mapa: transparente
            pix = (u8)(vram[(((py & 7) << 3) | (px & 7)) & 0x7FFF] >> 8);   // tile 0
        } else {
            const int tx = (px >> 3) & 127, ty = (py >> 3) & 127;
            const u8 tile = (u8)vram[(ty << 7) | tx];
            pix = (u8)(vram[((tile << 6) | ((py & 7) << 3) | (px & 7)) & 0x7FFF] >> 8);
        }
        (void)msize2;
        if (bg1 && pix) {
            if (z1 > L.z[x]) {
                u16 col = direct ? (u16)(((pix & 7) << 2) | ((((pix >> 3) & 7) << 2) << 5) | ((((pix >> 6) & 3) << 3) << 10))
                                 : cgram[pix];
                L.col[x] = col; L.z[x] = (u8)z1;
            }
        }
        if (bg2 && (pix & 0x7F)) {
            const int z = (pix & 0x80) ? z2hi : z2lo;
            if (z > L.z[x]) { L.col[x] = cgram[pix & 0x7F]; L.z[x] = (u8)z; }
        }
    }
}

// ---------------------------------------------------------------- sprites
// Linha do sprite que cai na linha da tela. No entrelaçado com "OBJ interlace" o sprite fica com metade da altura.
int Ppu::obj_row(int line, int sy) const {
    int r = (line - sy) & 0xFF;
    if (field_ >= 0 && (setini_ & 2)) r = r * 2 + field_;
    return r;
}

// Monta a linha de sprites (cor, paleta e prioridade por pixel) uma vez por linha.
void Ppu::eval_obj(int y) {
    std::memset(obj_line_col_, 0, sizeof(obj_line_col_));
    const int line = y - 1;   // sprites aparecem uma linha abaixo do valor Y
    const int sz = obsel_ >> 5;
    int first = oam_prio_ ? ((oamadd_reload_ >> 1) & 0x7F) : 0;
    int found[32]; int nfound = 0;
    for (int n = 0; n < 128; ++n) {
        const int i = (first + n) & 127;
        const u8 hi = oam[0x200 + (i >> 2)] >> ((i & 3) * 2);
        int x = oam[i * 4] | ((hi & 1) << 8);
        if (x >= 256) x -= 512;
        const bool large = hi & 2;
        const int w = kObjSize[sz][large][0], h = kObjSize[sz][large][1];
        int row = obj_row(line, oam[i * 4 + 1]);
        if (row >= h) continue;
        if (x <= -w || x >= 256) continue;
        if (nfound == 32) { range_over_ = true; break; }
        found[nfound++] = i;
    }
    // Até 34 pedaços de 8 pixels por linha; os sprites são desenhados do último para o primeiro
    // para que o de menor índice fique na frente.
    int slivers = 0;
    struct Sl { int x; u16 addr; u8 attr; bool flip; } sl[34];
    int nsl = 0;
    for (int k = 0; k < nfound; ++k) {
        const int i = found[k];
        const u8 hi = oam[0x200 + (i >> 2)] >> ((i & 3) * 2);
        int x = oam[i * 4] | ((hi & 1) << 8);
        if (x >= 256) x -= 512;
        const bool large = hi & 2;
        const int w = kObjSize[sz][large][0], h = kObjSize[sz][large][1];
        const u8 attr = oam[i * 4 + 3];
        const int tile = oam[i * 4 + 2] | ((attr & 1) << 8);
        int row = obj_row(line, oam[i * 4 + 1]);
        if (attr & 0x80) row = h - 1 - row;   // espelho vertical
        const u16 base = (u16)(((obsel_ & 7) << 13));
        const u16 name_off = (tile & 0x100) ? (u16)((((obsel_ >> 3) & 3) + 1) << 12) : 0;
        const int trow = row >> 3, frow = row & 7;
        const int ncols = w >> 3;
        for (int cidx = 0; cidx < ncols; ++cidx) {
            const int col = (attr & 0x40) ? (ncols - 1 - cidx) : cidx;
            const int sx = x + cidx * 8;
            if (sx <= -8 || sx >= 256) continue;
            if (slivers == 34) { time_over_ = true; break; }
            ++slivers;
            const int t = ((tile & 0xF0) + (trow << 4)) & 0xF0;
            const int tt = t | ((tile + col) & 0x0F);
            sl[nsl++] = {sx, (u16)(base + name_off + tt * 16 + frow), attr, (attr & 0x40) != 0};
        }
        if (slivers == 34 && time_over_) break;
    }
    // Desenha do último pedaço para o primeiro (o primeiro sprite da lista fica por cima)
    for (int s = nsl - 1; s >= 0; --s) {
        const Sl& p = sl[s];
        const u16 p01 = vram[p.addr & 0x7FFF], p23 = vram[(p.addr + 8) & 0x7FFF];
        for (int i = 0; i < 8; ++i) {
            const int x = p.x + i;
            if (x < 0 || x >= 256) continue;
            const int b = p.flip ? i : 7 - i;
            const u8 c = (u8)(((p01 >> b) & 1) | (((p01 >> (b + 8)) & 1) << 1) |
                              (((p23 >> b) & 1) << 2) | (((p23 >> (b + 8)) & 1) << 3));
            if (!c) continue;
            obj_line_col_[x] = c;
            obj_line_pal_[x] = (u8)((p.attr >> 1) & 7);
            obj_line_prio_[x] = (u8)((p.attr >> 4) & 3);
        }
    }
}

void Ppu::draw_obj(Layer& L, const u8* zprio, const u8* wmask, bool use_win) {
    for (int x = 0; x < 256; ++x) {
        const u8 c = obj_line_col_[x];
        if (!c) continue;
        if (use_win && wmask[x]) continue;
        const int z = zprio[obj_line_prio_[x]];
        if (z <= L.z[x]) continue;
        L.col[x] = cgram[128 + (obj_line_pal_[x] << 4) + c];
        L.z[x] = (u8)z;
        L.obj_math[x] = obj_line_pal_[x] >= 4;
    }
}

// ---------------------------------------------------------------- linha completa
void Ppu::render_line(int y, u32* out) {
    if (inidisp_ & 0x80) {   // tela desligada (force blank)
        for (int x = 0; x < 256; ++x) out[x] = color_lut[0];
        return;
    }
    const int mode = bgmode_ & 7;
    u16 line[256];
    if ((setini_ & 1) && (mode == 5 || mode == 6)) {
        // Entrelaçado (448 linhas): junta as duas linhas do par numa só (imagem estável em 224 linhas)
        u16 other[256];
        compose_line(y, 0, line);
        compose_line(y, 1, other);
        for (int x = 0; x < 256; ++x) {
            const u16 a = line[x], b = other[x];
            line[x] = (u16)((((a & 31) + (b & 31)) >> 1) | (((((a >> 5) & 31) + ((b >> 5) & 31)) >> 1) << 5) |
                            (((((a >> 10) & 31) + ((b >> 10) & 31)) >> 1) << 10));
        }
    } else {
        compose_line(y, -1, line);
    }
    const u16* scale = bright_tab_[inidisp_ & 15];
    for (int x = 0; x < 256; ++x) {
        const u16 r = line[x];
        const u16 c = (u16)(scale[r & 31] | (scale[(r >> 5) & 31] << 5) | (scale[(r >> 10) & 31] << 10));
        out[x] = color_lut[c];
    }
}

// Monta uma linha (cores BGR555 antes do brilho). field: -1 normal, 0/1 = linha par/ímpar do entrelaçado.
void Ppu::compose_line(int y, int field, u16* out) {
    field_ = field;
    const int mode = bgmode_ & 7;
    const bool hires = (mode == 5 || mode == 6);
    const bool pseudo = setini_ & 0x08;
    const bool bg3hi = (mode == 1) && (bgmode_ & 0x08);

    ZTable zt = kZ[mode];
    if (bg3hi) zt.bg[2][1] = 13;

    eval_obj(y);

    u8 win[6][256];
    for (int l = 0; l < 6; ++l) win_layer(l, win[l]);

    // Tela principal (main) e secundária (sub). Em alta resolução, a principal usa os pixels ímpares
    // e a secundária os pares.
    for (int screen = 0; screen < 2; ++screen) {
        Layer& L = screen == 0 ? main_ : sub_;
        const u8 en = screen == 0 ? tm_ : ts_;
        const u8 wen = screen == 0 ? tmw_ : tsw_;
        std::memset(L.z, 0, sizeof(L.z));
        std::memset(L.obj_math, 0, sizeof(L.obj_math));
        std::memset(L.layer, 5, sizeof(L.layer));
        const int phase = hires ? (screen == 0 ? 1 : 0) : -1;
        auto mark_layer = [&](int layer, const u8* zbefore) {
            for (int x = 0; x < 256; ++x) if (L.z[x] != zbefore[x]) L.layer[x] = (u8)layer;
        };
        u8 zsave[256];
        if (mode == 7) {
            const bool b1 = en & 1, b2 = (en & 2) && (setini_ & 0x40);
            // BG1 e BG2 do modo 7 saem do mesmo pixel; desenhados separados por causa das janelas
            if (b1) {
                std::memcpy(zsave, L.z, 256);
                Layer T; std::memset(T.z, 0, sizeof(T.z));
                draw_bg_mode7(y, T, zt.bg[0][0], 0, 0, true, false);
                for (int x = 0; x < 256; ++x) {
                    if (!T.z[x] || ((wen & 1) && win[0][x])) continue;
                    if (T.z[x] > L.z[x]) { L.z[x] = T.z[x]; L.col[x] = T.col[x]; }
                }
                mark_layer(0, zsave);
            }
            if (b2) {
                std::memcpy(zsave, L.z, 256);
                Layer T; std::memset(T.z, 0, sizeof(T.z));
                draw_bg_mode7(y, T, 0, zt.bg[1][0], zt.bg[1][1], false, true);
                for (int x = 0; x < 256; ++x) {
                    if (!T.z[x] || ((wen & 2) && win[1][x])) continue;
                    if (T.z[x] > L.z[x]) { L.z[x] = T.z[x]; L.col[x] = T.col[x]; }
                }
                mark_layer(1, zsave);
            }
        } else {
            for (int bg = 0; bg < 4; ++bg) {
                const int bpp = kBpp[mode][bg];
                if (!bpp || !(en & (1 << bg))) continue;
                std::memcpy(zsave, L.z, 256);
                Layer T; std::memset(T.z, 0, sizeof(T.z));
                const bool opt = (mode == 2 || mode == 4 || mode == 6) && bg < 2;
                draw_bg(bg, y, bpp, T, zt.bg[bg][0], zt.bg[bg][1], opt, phase);
                const bool use_w = wen & (1 << bg);
                for (int x = 0; x < 256; ++x) {
                    if (!T.z[x] || (use_w && win[bg][x])) continue;
                    if (T.z[x] > L.z[x]) { L.z[x] = T.z[x]; L.col[x] = T.col[x]; }
                }
                mark_layer(bg, zsave);
            }
        }
        if (en & 0x10) {
            std::memcpy(zsave, L.z, 256);
            draw_obj(L, zt.obj, win[4], wen & 0x10);
            mark_layer(4, zsave);
        }
    }

    // Color math
    const u16 backdrop = cgram[0];
    const bool use_sub = cgwsel_ & 2;
    const bool subtract = cgadsub_ & 0x80, half = cgadsub_ & 0x40;
    const int black_mode = (cgwsel_ >> 6) & 3, math_mode = (cgwsel_ >> 4) & 3;
    for (int x = 0; x < 256; ++x) {
        const int ml = main_.z[x] ? main_.layer[x] : 5;
        u16 mc = main_.z[x] ? main_.col[x] : backdrop;
        const bool sub_bd = !sub_.z[x];
        const u16 sc = sub_bd ? fixed_color_ : sub_.col[x];
        const bool inwin = win[5][x];
        bool black = false;
        switch (black_mode) {
        case 1: black = !inwin; break;
        case 2: black = inwin; break;
        case 3: black = true; break;
        }
        bool math_ok = true;
        switch (math_mode) {
        case 1: math_ok = inwin; break;
        case 2: math_ok = !inwin; break;
        case 3: math_ok = false; break;
        }
        if (black) mc = 0;
        bool do_math = math_ok && (cgadsub_ & (1 << ml));
        if (ml == 4 && !main_.obj_math[x]) do_math = false;
        u16 result = mc;
        if (do_math && !hires) {
            const u16 other = use_sub ? sc : fixed_color_;
            const bool halve = half && !black && !(use_sub && sub_bd);
            int r1 = mc & 31, g1 = (mc >> 5) & 31, b1 = (mc >> 10) & 31;
            int r2 = other & 31, g2 = (other >> 5) & 31, b2 = (other >> 10) & 31;
            int r, g, b;
            if (!subtract) { r = r1 + r2; g = g1 + g2; b = b1 + b2; }
            else { r = r1 - r2; g = g1 - g2; b = b1 - b2; }
            if (halve) { r >>= 1; g >>= 1; b >>= 1; }
            r = std::clamp(r, 0, 31); g = std::clamp(g, 0, 31); b = std::clamp(b, 0, 31);
            result = (u16)(r | (g << 5) | (b << 10));
        }
        if (hires || pseudo) {
            // Alta resolução: o par de pixels (secundário, principal) vira um pixel com a média das cores
            u16 s2 = sub_bd ? backdrop : sub_.col[x];
            if (black) s2 = 0;
            const int r = ((result & 31) + (s2 & 31)) >> 1;
            const int g = (((result >> 5) & 31) + ((s2 >> 5) & 31)) >> 1;
            const int b = (((result >> 10) & 31) + ((s2 >> 10) & 31)) >> 1;
            result = (u16)(r | (g << 5) | (b << 10));
        }
        out[x] = result;
    }
}

void Ppu::init_tables() {
    for (int b = 0; b < 16; ++b)
        for (int c = 0; c < 32; ++c) bright_tab_[b][c] = (u16)((c * (b + 1)) / 16);
}

// ---------------------------------------------------------------- save state
void Ppu::serialize(std::vector<u8>& out) const {
    auto put = [&](const void* p, size_t n) { const u8* b = (const u8*)p; out.insert(out.end(), b, b + n); };
    put(vram.data(), sizeof(vram)); put(cgram.data(), sizeof(cgram)); put(oam.data(), sizeof(oam));
    put(&regs_begin_, (size_t)((const u8*)&regs_end_ - (const u8*)&regs_begin_));
}
bool Ppu::deserialize(const u8* d, size_t len, size_t& pos) {
    auto get = [&](void* p, size_t n) { if (pos + n > len) return false; std::memcpy(p, d + pos, n); pos += n; return true; };
    return get(vram.data(), sizeof(vram)) && get(cgram.data(), sizeof(cgram)) && get(oam.data(), sizeof(oam)) &&
           get(&regs_begin_, (size_t)((const u8*)&regs_end_ - (const u8*)&regs_begin_));
}

}  // namespace snes
