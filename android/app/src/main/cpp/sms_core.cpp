#include "sms_core.hpp"

#include <algorithm>
#include <cmath>

#include "audio_engine.hpp"

namespace sms {

namespace {
constexpr u32 kStateMagic = 0x53534D41;   // "AMSS"
constexpr u32 kStateVersion = 1;

u32 tv_adjust(u32 abgr) {
    float r = (float)(abgr & 0xFF) / 255.0f, g = (float)((abgr >> 8) & 0xFF) / 255.0f, b = (float)((abgr >> 16) & 0xFF) / 255.0f;
    r = std::pow(r, 1.08f); g = std::pow(g, 1.08f); b = std::pow(b, 1.08f);
    const float rr = 0.92f * r + 0.06f * g + 0.02f * b;
    const float gg = 0.04f * r + 0.92f * g + 0.04f * b;
    const float bb = 0.02f * r + 0.06f * g + 0.92f * b;
    auto q = [](float v) { return (u32)std::clamp((int)std::lround(v * 255.0f), 0, 255); };
    return 0xFF000000u | (q(bb) << 16) | (q(gg) << 8) | q(rr);
}

template <class T>
void put(std::vector<u8>& out, const T& v) {
    const u8* p = reinterpret_cast<const u8*>(&v);
    out.insert(out.end(), p, p + sizeof(T));
}
template <class T>
bool get(const u8* d, size_t len, size_t& pos, T& v) {
    if (pos + sizeof(T) > len) return false;
    std::memcpy(&v, d + pos, sizeof(T));
    pos += sizeof(T);
    return true;
}
bool getn(const u8* d, size_t len, size_t& pos, void* dst, size_t n) {
    if (pos + n > len) return false;
    std::memcpy(dst, d + pos, n);
    pos += n;
    return true;
}
}  // namespace

// ============================================================================ PSG
void Psg::reset() {
    for (auto& t : tone_) t = 0;
    for (auto& v : vol_) v = 15;
    noise_ = 0; latch_ = 0;
    for (auto& c : cnt_) c = 1;
    for (auto& o : outb_) o = false;
    lfsr_ = 0x8000; nflip_ = false;
    stereo = 0xFF;
    out_l = out_r = 0;
    if (!vtab_ok_) {
        for (int i = 0; i < 15; ++i) vtab_[i] = 0.3f * 0.25f * std::pow(10.0f, -0.1f * (float)i);   // 2 dB por passo
        vtab_[15] = 0;
        vtab_ok_ = true;
    }
}

void Psg::write(u8 v) {
    if (v & 0x80) {
        latch_ = (v >> 4) & 7;
        const int ch = latch_ >> 1;
        if (latch_ & 1) vol_[ch] = v & 15;
        else if (ch < 3) tone_[ch] = (u16)((tone_[ch] & 0x3F0) | (v & 15));
        else { noise_ = v & 7; lfsr_ = 0x8000; }
    } else {
        const int ch = latch_ >> 1;
        if (latch_ & 1) vol_[ch] = v & 15;
        else if (ch < 3) tone_[ch] = (u16)((tone_[ch] & 0x00F) | ((v & 0x3F) << 4));
        else { noise_ = v & 7; lfsr_ = 0x8000; }
    }
}

void Psg::tick() {
    for (int ch = 0; ch < 3; ++ch) {
        if (--cnt_[ch] <= 0) {
            cnt_[ch] = tone_[ch] ? tone_[ch] : 1;
            outb_[ch] = !outb_[ch];
        }
    }
    if (--cnt_[3] <= 0) {
        const int sel = noise_ & 3;
        cnt_[3] = sel == 3 ? (tone_[2] ? tone_[2] : 1) : (0x10 << sel);
        nflip_ = !nflip_;
        if (nflip_) {
            const u16 fb = (noise_ & 4) ? (u16)((lfsr_ ^ (lfsr_ >> 3)) & 1) : (u16)(lfsr_ & 1);
            lfsr_ = (u16)((lfsr_ >> 1) | (fb << 15));
        }
        outb_[3] = lfsr_ & 1;
    }
    float l = 0, r = 0;
    for (int ch = 0; ch < 4; ++ch) {
        if (!outb_[ch]) continue;
        const float v = vtab_[vol_[ch]];
        if (stereo & (0x10 << ch)) l += v;
        if (stereo & (1 << ch)) r += v;
    }
    out_l = l; out_r = r;
}

void Psg::serialize(std::vector<u8>& out) const {
    put(out, tone_); put(out, vol_); put(out, noise_); put(out, latch_);
    put(out, cnt_); put(out, outb_); put(out, lfsr_); put(out, nflip_); put(out, stereo);
}
bool Psg::deserialize(const u8* d, size_t len, size_t& pos) {
    return get(d, len, pos, tone_) && get(d, len, pos, vol_) && get(d, len, pos, noise_) && get(d, len, pos, latch_) &&
           get(d, len, pos, cnt_) && get(d, len, pos, outb_) && get(d, len, pos, lfsr_) && get(d, len, pos, nflip_) &&
           get(d, len, pos, stereo);
}

// ============================================================================ VDP
void Vdp::reset() {
    std::memset(reg, 0, sizeof(reg));
    reg[2] = 0x0E; reg[5] = 0x7E; reg[10] = 0xFF;
    status = 0; hint_pending = false;
    addr_ = 0; code_ = 0; latch_ = 0; rbuf_ = 0; ggl_ = 0; second_ = false; line_counter_ = 0;
    vram.fill(0);
    cram.fill(0);
    rebuild_palette();
}

u32 Vdp::convert(int i) const {
    u32 r, g, b;
    if (gg) {
        const u32 c = (u32)(cram[i * 2] | cram[i * 2 + 1] << 8);
        r = (c & 15) * 17; g = ((c >> 4) & 15) * 17; b = ((c >> 8) & 15) * 17;
    } else {
        const u32 c = cram[i];
        r = (c & 3) * 85; g = ((c >> 2) & 3) * 85; b = ((c >> 4) & 3) * 85;
    }
    const u32 abgr = 0xFF000000u | (b << 16) | (g << 8) | r;
    return lcd ? tv_adjust(abgr) : abgr;
}

void Vdp::rebuild_palette() {
    for (int i = 0; i < 32; ++i) pal[i] = convert(i);
    // Cores fixas do TMS9918 (RGB de referência amplamente usado); a cor 0 é "transparente".
    static const u8 kRgb[16][3] = {{0, 0, 0}, {0, 0, 0}, {33, 200, 66}, {94, 220, 120}, {84, 85, 237}, {125, 118, 252},
                                   {212, 82, 77}, {66, 235, 245}, {252, 85, 84}, {255, 121, 120}, {212, 193, 84},
                                   {230, 206, 128}, {33, 176, 59}, {201, 91, 186}, {204, 204, 204}, {255, 255, 255}};
    for (int i = 0; i < 16; ++i) {
        const u32 abgr = 0xFF000000u | ((u32)kRgb[i][2] << 16) | ((u32)kRgb[i][1] << 8) | kRgb[i][0];
        tms[i] = lcd ? tv_adjust(abgr) : abgr;
    }
}

u8 Vdp::vcounter(int ln, bool pal_mode) const {
    const int h = height();
    if (!pal_mode) {
        const int top = h == 192 ? 0xDA : 0xEA;            // NTSC: 0x00-0xDA (192) ou 0x00-0xEA (224), depois volta 6
        return (u8)(ln <= top ? ln : ln - 6);
    }
    const int top = h == 192 ? 0xF2 : h == 224 ? 0x102 : 0x10A;   // PAL: depois volta 57
    return (u8)(ln <= top ? ln : ln - 57);
}

void Vdp::cram_write(u16 a, u8 v) {
    if (gg) {
        if (!(a & 1)) { ggl_ = v; return; }
        const int i = (a >> 1) & 31;
        cram[i * 2] = ggl_;
        cram[i * 2 + 1] = v & 0x0F;
        pal[i] = convert(i);
    } else {
        const int i = a & 31;
        cram[i] = v & 0x3F;
        pal[i] = convert(i);
    }
}

u8 Vdp::read_data() {
    second_ = false;
    const u8 v = rbuf_;
    rbuf_ = vram[addr_];
    addr_ = (u16)((addr_ + 1) & 0x3FFF);
    return v;
}

u8 Vdp::read_status() {
    second_ = false;
    const u8 v = (u8)((status & 0xE0) | ((reg[0] & 4) ? 0x1F : (status & 0x1F)));   // modo 4: bits baixos em 1
    status = 0;
    hint_pending = false;
    return v;
}

void Vdp::write_data(u8 v) {
    second_ = false;
    if (code_ == 3) cram_write(addr_, v);
    else vram[addr_] = v;
    rbuf_ = v;
    addr_ = (u16)((addr_ + 1) & 0x3FFF);
}

void Vdp::write_ctrl(u8 v) {
    if (!second_) {
        second_ = true;
        latch_ = v;
        addr_ = (u16)((addr_ & 0x3F00) | v);
        return;
    }
    second_ = false;
    code_ = v >> 6;
    addr_ = (u16)(latch_ | (v & 0x3F) << 8);
    if (code_ == 0) {
        rbuf_ = vram[addr_];
        addr_ = (u16)((addr_ + 1) & 0x3FFF);
    } else if (code_ == 2) {
        reg[v & 15] = latch_;
    }
}

void Vdp::start_line(int ln) {
    const int h = height();
    if (ln <= h) {
        if (line_counter_ == 0) { line_counter_ = reg[10]; hint_pending = true; }
        else --line_counter_;
    } else {
        line_counter_ = reg[10];
    }
    if (ln == h + 1) status |= 0x80;
}

void Vdp::render_line(int y, u32* out) {
    if (!(reg[0] & 4)) { render_legacy(y, out); return; }
    const u32 backdrop = pal[16 + (reg[7] & 15)];
    const bool ext = height() != 192;   // 224/240 linhas: mapa de 32 linhas, base própria
    if (!(reg[1] & 0x40)) {
        for (int x = 0; x < 256; ++x) out[x] = backdrop;
        return;
    }
    u8 bgc[256];
    u8 bgp[256];
    const int nt = ext ? (((reg[2] & 0x0C) << 10) | 0x700) : ((reg[2] & 0x0E) << 10);
    int xs = reg[8];
    if (y < 16 && (reg[0] & 0x40)) xs = 0;
    for (int x = 0; x < 256; ++x) {
        const int vs = ((reg[0] & 0x80) && (x >> 3) >= 24) ? 0 : reg[9];
        const int my = ext ? ((y + vs) & 255) : ((y + vs) % 224);
        const int hx = (x - xs) & 255;
        const int ad = (nt + ((my >> 3) * 32 + (hx >> 3)) * 2) & 0x3FFF;
        const u16 e = (u16)(vram[ad] | vram[(ad + 1) & 0x3FFF] << 8);
        int ly = my & 7;
        if (e & 0x400) ly = 7 - ly;
        const int bit = (e & 0x200) ? (hx & 7) : 7 - (hx & 7);
        const int pa = (((e & 0x1FF) << 5) + ly * 4) & 0x3FFF;
        const int ci = ((vram[pa] >> bit) & 1) | (((vram[pa + 1] >> bit) & 1) << 1) |
                       (((vram[pa + 2] >> bit) & 1) << 2) | (((vram[pa + 3] >> bit) & 1) << 3);
        bgc[x] = (u8)(ci | ((e & 0x800) ? 16 : 0));
        bgp[x] = (u8)(((e & 0x1000) && ci) ? 1 : 0);
    }

    // sprites
    u8 spc[256];
    std::memset(spc, 0, sizeof(spc));
    const int sat = (reg[5] & 0x7E) << 7;
    const bool tall = reg[1] & 2;
    const int zoom = (reg[1] & 1) ? 2 : 1;
    const int total = (tall ? 16 : 8) * zoom;
    int idx[8];
    int n = 0;
    for (int i = 0; i < 64; ++i) {
        const int sy = vram[(sat + i) & 0x3FFF];
        if (sy == 0xD0 && !ext) break;   // fim da lista (só nas telas de 192 linhas)
        const int top = (sy > 0xF0 ? sy - 256 : sy) + 1;
        if (y >= top && y < top + total) {
            if (n == 8) { status |= 0x40; break; }
            idx[n++] = i;
        }
    }
    for (int k = 0; k < n; ++k) {
        const int i = idx[k];
        const int sy = vram[(sat + i) & 0x3FFF];
        const int top = (sy > 0xF0 ? sy - 256 : sy) + 1;
        const int sx = vram[(sat + 0x80 + i * 2) & 0x3FFF] - ((reg[0] & 8) ? 8 : 0);
        int tile = vram[(sat + 0x81 + i * 2) & 0x3FFF];
        if (tall) tile &= 0xFE;
        if (reg[6] & 4) tile |= 0x100;
        const int row = (y - top) / zoom;
        const int pa = (((tile + (row >> 3)) << 5) + (row & 7) * 4) & 0x3FFF;
        for (int px = 0; px < 8 * zoom; ++px) {
            const int dx = sx + px;
            if (dx < 0 || dx > 255) continue;
            const int bit = 7 - px / zoom;
            const int ci = ((vram[pa] >> bit) & 1) | (((vram[pa + 1] >> bit) & 1) << 1) |
                           (((vram[pa + 2] >> bit) & 1) << 2) | (((vram[pa + 3] >> bit) & 1) << 3);
            if (!ci) continue;
            if (spc[dx]) status |= 0x20;
            else spc[dx] = (u8)(16 + ci);
        }
    }

    const bool mask = reg[0] & 0x20;
    for (int x = 0; x < 256; ++x) {
        if (mask && x < 8) { out[x] = backdrop; continue; }
        out[x] = (spc[x] && !bgp[x]) ? pal[spc[x]] : pal[bgc[x]];
    }
}


// Modos clássicos do TMS9918 (SG-1000 e jogos antigos): Gráfico 1 e 2, Texto e Multicor, com os 32 sprites
// (4 por linha, flag de 5º sprite e colisão).
void Vdp::render_legacy(int y, u32* out) {
    const u32 backdrop = tms[reg[7] & 15];
    if (!(reg[1] & 0x40)) {
        for (int x = 0; x < 256; ++x) out[x] = backdrop;
        return;
    }
    u8 line[256];
    std::memset(line, 0, sizeof(line));
    const int nt = (reg[2] & 0x0F) << 10;
    const int ct = reg[3] << 6;
    const int pg = (reg[4] & 7) << 11;
    const int row = y >> 3, ly = y & 7;
    auto V = [&](int a) { return vram[a & 0x3FFF]; };
    if (reg[1] & 0x10) {                                   // texto: 40 colunas de 6 pixels
        const u8 fg = reg[7] >> 4, bg = reg[7] & 15;
        for (int cx = 0; cx < 40; ++cx) {
            const u8 bits = V(pg + V(nt + row * 40 + cx) * 8 + ly);
            for (int px = 0; px < 6; ++px) line[8 + cx * 6 + px] = (bits & (0x80 >> px)) ? fg : bg;
        }
    } else if (reg[1] & 0x08) {                            // multicor: blocos de 4x4
        for (int cx = 0; cx < 32; ++cx) {
            const u8 b = V(pg + V(nt + row * 32 + cx) * 8 + ((row & 3) * 2) + (ly >> 2));
            for (int px = 0; px < 8; ++px) line[cx * 8 + px] = (px < 4) ? (b >> 4) : (b & 15);
        }
    } else {
        for (int cx = 0; cx < 32; ++cx) {
            const int name = V(nt + row * 32 + cx);
            u8 bits, c;
            if (reg[0] & 2) {                              // gráfico 2: três bancos de 256 caracteres
                const int idx = ((row >> 3) << 8) | name;
                const int pi = idx & (((reg[4] & 3) << 8) | 0xFF);
                const int ci = idx & (((reg[3] & 0x7F) << 3) | 7);
                bits = V(((reg[4] & 4) << 11) + (pi << 3) + ly);
                c = V(((reg[3] & 0x80) << 6) + (ci << 3) + ly);
            } else {                                       // gráfico 1
                bits = V(pg + name * 8 + ly);
                c = V(ct + (name >> 3));
            }
            for (int px = 0; px < 8; ++px) line[cx * 8 + px] = (bits & (0x80 >> px)) ? (c >> 4) : (c & 15);
        }
    }

    // sprites
    u8 spc[256], drawn[256];
    std::memset(spc, 0, sizeof(spc));
    std::memset(drawn, 0, sizeof(drawn));
    const int sat = (reg[5] & 0x7F) << 7;
    const int sp = (reg[6] & 7) << 11;
    const bool big = reg[1] & 2;
    const int mag = (reg[1] & 1) ? 2 : 1;
    const int size = (big ? 16 : 8) * mag;
    int count = 0;
    for (int i = 0; i < 32; ++i) {
        const int sy = V(sat + i * 4);
        if (sy == 0xD0) break;
        const int top = (sy > 0xE0 ? sy - 256 : sy) + 1;
        if (y < top || y >= top + size) continue;
        if (++count > 4) {                                 // 5º sprite na linha: avisa e não desenha
            if (!(status & 0x40)) status = (u8)((status & 0xE0) | 0x40 | i);
            break;
        }
        int sx = V(sat + i * 4 + 1);
        int tile = V(sat + i * 4 + 2);
        const u8 colr = V(sat + i * 4 + 3);
        if (colr & 0x80) sx -= 32;
        if (big) tile &= 0xFC;
        const int r = (y - top) / mag;
        for (int px = 0; px < size; ++px) {
            const int pxi = px / mag;
            const int pa = sp + tile * 8 + (r & 7) + ((r >= 8) ? 8 : 0) + ((pxi >= 8) ? 16 : 0);
            if (!(V(pa) & (0x80 >> (pxi & 7)))) continue;
            const int dx = sx + px;
            if (dx < 0 || dx > 255) continue;
            if (drawn[dx]) { status |= 0x20; continue; }
            drawn[dx] = 1;
            spc[dx] = colr & 15;
        }
    }
    for (int x = 0; x < 256; ++x) {
        const u8 c = spc[x] ? spc[x] : line[x];
        out[x] = c ? tms[c] : backdrop;
    }
}

void Vdp::serialize(std::vector<u8>& out) const {
    put(out, reg); put(out, status); put(out, hint_pending);
    out.insert(out.end(), vram.begin(), vram.end());
    out.insert(out.end(), cram.begin(), cram.end());
    put(out, addr_); put(out, code_); put(out, latch_); put(out, rbuf_); put(out, ggl_); put(out, second_); put(out, line_counter_);
}
bool Vdp::deserialize(const u8* d, size_t len, size_t& pos) {
    if (!get(d, len, pos, reg) || !get(d, len, pos, status) || !get(d, len, pos, hint_pending)) return false;
    if (!getn(d, len, pos, vram.data(), vram.size()) || !getn(d, len, pos, cram.data(), cram.size())) return false;
    if (!get(d, len, pos, addr_) || !get(d, len, pos, code_) || !get(d, len, pos, latch_) || !get(d, len, pos, rbuf_) ||
        !get(d, len, pos, ggl_) || !get(d, len, pos, second_) || !get(d, len, pos, line_counter_)) return false;
    rebuild_palette();
    return true;
}

// ============================================================================ sistema
Sms::Sms() : cpu(*this) {
    psg.reset();
    vdp.reset();
}

bool Sms::detect_codemasters() const {
    if (rom_.size() < 0x8000) return false;
    const u8* h = &rom_[0x7FE0];
    auto w = [&](int o) { return (u16)(h[o] | h[o + 1] << 8); };
    // Assinatura do cabeçalho Codemasters: o word em $7FE8 é o complemento do word em $7FE6 (chance de acerto
    // por acaso: 1 em 65536), e esse word é a soma dos três words anteriores.
    const u16 chk = w(6);
    return chk != 0 && w(8) == (u16)(0x10000 - chk);
}

bool Sms::load_rom(const u8* data, size_t size, bool gg, bool pal, bool sg) {
    if (size >= 0x4000 + 512 && (size % 0x4000) == 512) { data += 512; size -= 512; }   // cabeçalho de copiadora
    if (size < 0x2000) return false;
    size_t padded = (size + 0x3FFF) & ~(size_t)0x3FFF;
    rom_.assign(padded, 0xFF);
    std::memcpy(rom_.data(), data, size);
    banks_ = (int)(padded / 0x4000);
    gg_ = gg;
    pal_ = pal && !gg;            // o Game Gear só existe em 60 Hz
    sg_ = sg && !gg;
    mapper_ = sg_ ? None : (detect_codemasters() ? Codemasters : Sega);
    sram_.assign(0x8000, 0);
    sram_used_ = false;
    reset();
    return true;
}

void Sms::reset() {
    ram_.fill(0);
    cpu.reset();
    cpu.sp = 0xDFF0;
    vdp.gg = gg_;
    vdp.reset();
    psg.reset();
    bank_[0] = 0; bank_[1] = 1; bank_[2] = 2;
    ctl_fffc_ = 0;
    io_ctl_ = 0xFF; mem_ctl_ = 0;
    keys_ = 0; start_prev_ = false;
    line_ = 0; line_cycles_ = 0; budget_ = 0; psg_acc_ = 0; irq_prev_ = false;
    sram_dirty_ = false;
    lcd_on_ = lcd_req_.load(std::memory_order_relaxed);
    vdp.lcd = lcd_on_;
    vdp.rebuild_palette();
    psg_l_.clear(); psg_r_.clear();
    acc_l_ = acc_r_ = filled_ = 0;
    lp_l_ = lp_r_ = dc_in_l_ = dc_in_r_ = dc_out_l_ = dc_out_r_ = 0;
    fb_.fill(0xFF000000u);
}

void Sms::set_keys(u16 pressed) {
    keys_ = pressed;
    const bool st = pressed & Key::Start;
    if (!gg_ && !sg_ && st && !start_prev_) cpu.nmi_pending = true;   // Master System: o botão Pause gera NMI
    start_prev_ = st;
}

void Sms::load_save_data(const u8* d, size_t len) {
    if (sram_.empty()) sram_.assign(0x8000, 0);
    std::memcpy(sram_.data(), d, std::min(len, sram_.size()));
    sram_used_ = true;
}

// ---------------------------------------------------------------- memória
const u8* Sms::rom_page(int slot) const {
    return &rom_[((size_t)bank_[slot] % (size_t)banks_) * 0x4000];
}

u8 Sms::read(u16 a) {
    const u8 v = read_raw(a);
    if (!genie_.empty() && a < 0xC000) {
        for (const GenieCheat& g : genie_) if (g.addr == a && (!g.has_cmp || g.cmp == v)) return g.val;
    }
    return v;
}

u8 Sms::read_raw(u16 a) {
    if (a >= 0xC000) return ram_[a & (sg_ ? 0x7FF : 0x1FFF)];
    if (a < 0x4000) {
        if (mapper_ == Sega && a < 0x400) return rom_[a];   // o primeiro KB é sempre o banco 0
        return rom_page(0)[a];
    }
    if (a < 0x8000) return rom_page(1)[a - 0x4000];
    if (mapper_ == Sega && (ctl_fffc_ & 8)) return sram_[((ctl_fffc_ & 4) ? 0x4000 : 0) + (a - 0x8000)];
    return rom_page(2)[a - 0x8000];
}

void Sms::write(u16 a, u8 v) {
    if (a >= 0xC000) {
        ram_[a & (sg_ ? 0x7FF : 0x1FFF)] = v;
        if (mapper_ == Sega && a >= 0xFFFC) map_write(a, v);
        return;
    }
    if (mapper_ == None) return;
    if (mapper_ == Codemasters) {
        if (a == 0x0000) bank_[0] = v;
        else if (a == 0x4000) bank_[1] = v;
        else if (a == 0x8000) bank_[2] = v;
        return;
    }
    if (a >= 0x8000 && (ctl_fffc_ & 8)) {
        sram_[((ctl_fffc_ & 4) ? 0x4000 : 0) + (a - 0x8000)] = v;
        sram_dirty_ = true;
        sram_used_ = true;
    }
}

void Sms::map_write(u16 a, u8 v) {
    switch (a) {
        case 0xFFFC: ctl_fffc_ = v; break;
        case 0xFFFD: bank_[0] = v; break;
        case 0xFFFE: bank_[1] = v; break;
        default: bank_[2] = v; break;
    }
}

// ---------------------------------------------------------------- portas de E/S
u8 Sms::in(u16 port) {
    const u8 p = (u8)port;
    if (gg_ && p <= 6) {
        switch (p) {
            case 0: return (u8)(0x40 | ((keys_ & Key::Start) ? 0 : 0x80));
            case 5: return 0;
            default: return 0xFF;
        }
    }
    switch (p & 0xC1) {
        case 0x40: return vdp.vcounter(line_, pal_);
        case 0x41: return (u8)hlatch_;
        case 0x80: return vdp.read_data();
        case 0x81: return vdp.read_status();
        case 0xC0: {   // $DC: controle 1 (ativo em zero)
            u8 v = 0xFF;
            if (keys_ & Key::Up) v &= ~1;
            if (keys_ & Key::Down) v &= ~2;
            if (keys_ & Key::Left) v &= ~4;
            if (keys_ & Key::Right) v &= ~8;
            if (keys_ & Key::B1) v &= ~0x10;
            if (keys_ & Key::B2) v &= ~0x20;
            return v;
        }
        case 0xC1: {   // $DD: controle 2, RESET e linhas TH (a detecção de região lê o que o jogo escreveu em $3F)
            u8 v = 0x3F;
            v |= (u8)(!(io_ctl_ & 2) ? (io_ctl_ & 0x20) << 1 : 0x40);
            v |= (u8)(!(io_ctl_ & 8) ? (io_ctl_ & 0x80) : 0x80);
            return v;
        }
        default: return 0xFF;
    }
}

void Sms::out(u16 port, u8 v) {
    const u8 p = (u8)port;
    if (gg_ && p <= 6) {
        if (p == 6) psg.stereo = v;
        return;
    }
    switch (p & 0xC1) {
        case 0x00: mem_ctl_ = v; break;
        case 0x01:
            // TH como saída: escrever nela trava o contador horizontal
            if (((io_ctl_ ^ v) & 0xA0) && (v & 0xA0) && !(v & 0x0A)) {
                // (a janela de tempo é aproximada pelo ciclo dentro da linha)
            }
            io_ctl_ = v;
            hlatch_ = (int)(((long)line_cycles_ * 171 / kCyclesPerLine) & 0xFF);
            break;
        case 0x40: case 0x41: psg.write(v); break;
        case 0x80: vdp.write_data(v); break;
        case 0x81: vdp.write_ctrl(v); break;
        default: break;
    }
}

// ---------------------------------------------------------------- quadro
void Sms::run_frame(AudioEngine* audio, bool mute, float vol, bool skipRender) {
    const bool want = lcd_req_.load(std::memory_order_relaxed);
    if (want != lcd_on_) { lcd_on_ = want; vdp.lcd = want; vdp.rebuild_palette(); }
    skip_render_ = skipRender;
    psg_l_.clear(); psg_r_.clear();
    const int lines = pal_ ? kLinesPerFramePal : kLinesPerFrame;
    for (int ln = 0; ln < lines; ++ln) {
        line_ = ln;
        line_cycles_ = 0;
        vdp.start_line(ln);
        budget_ += kCyclesPerLine;
        while (budget_ > 0) {
            if (sg_) {   // SG-1000: a linha de interrupção do VDP vai para o NMI do Z80
                const bool i = vdp.irq();
                if (i && !irq_prev_) cpu.nmi_pending = true;
                irq_prev_ = i;
            }
            const int c = cpu.step();
            budget_ -= c;
            line_cycles_ += c;
            psg_acc_ += c;
            while (psg_acc_ >= 16) {
                psg_acc_ -= 16;
                psg.tick();
                psg_l_.push_back(psg.out_l);
                psg_r_.push_back(psg.out_r);
            }
        }
        const int vh = vdp.visible_height();
        if (ln < vh && !skip_render_) {
            if (!gg_) {
                vdp.render_line(ln, &fb_[(size_t)ln * kScreenW]);
            } else {
                vdp.render_line(ln, line_buf_);
                const int gy = ln - 24;
                if (gy >= 0 && gy < kGgH) std::memcpy(&fb_[(size_t)gy * kGgW], line_buf_ + 48, kGgW * sizeof(u32));
            }
        } else if (ln < vh) {
            // sem desenhar, os sprites ainda precisam acertar os flags de colisão/estouro
            u32 tmp[kScreenW];
            vdp.render_line(ln, tmp);
        }
    }
    if (!cheats_.empty()) for (const Cheat& c : cheats_) ram_[c.addr & 0x1FFF] = c.val;
    flush_audio(audio, mute, vol);
}

// Reamostra o PSG (223,7 kHz) para a taxa do aparelho com média de área (filtro de caixa),
// depois um passa-baixas leve conforme o filtro escolhido e o bloqueio de nível DC.
void Sms::flush_audio(AudioEngine* audio, bool mute, float vol) {
    if (audio_tap) {
        for (size_t i = 0; i < psg_l_.size(); ++i) { audio_tap->push_back(psg_l_[i]); audio_tap->push_back(psg_r_[i]); }
    }
    if (!audio || mute) { acc_l_ = acc_r_ = filled_ = 0; return; }
    const int sr = audio->sampleRate();
    const double per = ((pal_ ? kClockPal : kClockNtsc) / 16.0) / (double)sr * audio->rateCorrection();   // ticks do PSG por amostra de saída
    const float alpha = audio_filter_ == 2 ? 1.0f
        : 1.0f - std::exp(-6.2831853f * (audio_filter_ == 1 ? 6000.0f : 11000.0f) / (float)sr);
    for (size_t k = 0; k < psg_l_.size(); ++k) {
        double rem = 1.0;
        while (rem > 1e-9) {
            const double take = std::min(rem, per - filled_);
            acc_l_ += psg_l_[k] * take;
            acc_r_ += psg_r_[k] * take;
            filled_ += take;
            rem -= take;
            if (filled_ >= per - 1e-9) {
                float sl = (float)(acc_l_ / per), sr2 = (float)(acc_r_ / per);
                acc_l_ = acc_r_ = filled_ = 0;
                lp_l_ += (sl - lp_l_) * alpha;
                lp_r_ += (sr2 - lp_r_) * alpha;
                const float inL = lp_l_ * vol, inR = lp_r_ * vol;
                const float l = inL - dc_in_l_ + 0.9985f * dc_out_l_;
                const float r = inR - dc_in_r_ + 0.9985f * dc_out_r_;
                dc_in_l_ = inL; dc_out_l_ = l;
                dc_in_r_ = inR; dc_out_r_ = r;
                audio->pushSample(l, r);
            }
        }
    }
}

// ---------------------------------------------------------------- trapaças
// Formatos aceitos:
//   RAM            "00AAAAVV"   (endereço $C000-$DFFF + valor; escrito a cada quadro)
//   Game Genie     "XXX-XXX-XXX" (com comparação) ou "XXX-XXX": troca o byte lido da ROM naquele endereço
//                  (se o endereço for de RAM, vira uma trapaça de RAM).
void Sms::set_cheats(const std::vector<std::string>& codes) {
    cheats_.clear();
    genie_.clear();
    for (const std::string& raw : codes) {
        std::string s;
        for (char c : raw) if (c != '-' && c != ' ' && c != ':') s += c;
        int n[9];
        bool ok = s.size() == 8 || s.size() == 9 || s.size() == 6;
        for (size_t i = 0; ok && i < s.size(); ++i) {
            const char c = s[i];
            int h = -1;
            if (c >= '0' && c <= '9') h = c - '0';
            else if (c >= 'A' && c <= 'F') h = c - 'A' + 10;
            else if (c >= 'a' && c <= 'f') h = c - 'a' + 10;
            if (h < 0) ok = false; else n[i] = h;
        }
        if (!ok) continue;
        if (s.size() == 8) {
            const u16 addr = (u16)((n[2] << 12) | (n[3] << 8) | (n[4] << 4) | n[5]);
            if (addr < 0xC000) continue;
            cheats_.push_back({addr, (u8)((n[6] << 4) | n[7])});
            continue;
        }
        // Game Genie: ABC-DEF-GHI -> valor AB, endereço (F^F)CDE, comparação GI girada 2 bits à direita e XOR $BA
        const u8 val = (u8)((n[0] << 4) | n[1]);
        const u16 addr = (u16)(((n[5] ^ 0xF) << 12) | (n[2] << 8) | (n[3] << 4) | n[4]);
        if (addr >= 0xC000) { cheats_.push_back({addr, val}); continue; }
        GenieCheat g{addr, val, 0, false};
        if (s.size() == 9) {
            u8 c = (u8)((n[6] << 4) | n[8]);
            c = (u8)((c >> 2) | (c << 6));
            g.cmp = (u8)(c ^ 0xBA);
            g.has_cmp = true;
        }
        genie_.push_back(g);
    }
}

// ---------------------------------------------------------------- save state
void Sms::save_state_into(std::vector<u8>& out) const {
    out.clear();
    out.reserve(0x8000);
    put(out, kStateMagic);
    put(out, kStateVersion);
    out.insert(out.end(), ram_.begin(), ram_.end());
    const u32 ss = (u32)sram_.size();
    put(out, ss);
    out.insert(out.end(), sram_.begin(), sram_.end());
    put(out, bank_); put(out, ctl_fffc_); put(out, io_ctl_); put(out, mem_ctl_);
    put(out, line_); put(out, budget_); put(out, psg_acc_); put(out, hlatch_);
    cpu.serialize(out);
    vdp.serialize(out);
    psg.serialize(out);
}

std::vector<u8> Sms::save_state() const {
    std::vector<u8> v;
    save_state_into(v);
    return v;
}

bool Sms::load_state(const u8* d, size_t len) {
    size_t pos = 0;
    u32 magic = 0, ver = 0;
    if (!get(d, len, pos, magic) || !get(d, len, pos, ver) || magic != kStateMagic || ver != kStateVersion) return false;
    if (!getn(d, len, pos, ram_.data(), ram_.size())) return false;
    u32 ss = 0;
    if (!get(d, len, pos, ss) || ss != sram_.size() || !getn(d, len, pos, sram_.data(), ss)) return false;
    if (!get(d, len, pos, bank_) || !get(d, len, pos, ctl_fffc_) || !get(d, len, pos, io_ctl_) || !get(d, len, pos, mem_ctl_) ||
        !get(d, len, pos, line_) || !get(d, len, pos, budget_) || !get(d, len, pos, psg_acc_) || !get(d, len, pos, hlatch_)) return false;
    if (!cpu.deserialize(d, len, pos) || !vdp.deserialize(d, len, pos) || !psg.deserialize(d, len, pos)) return false;
    if (ctl_fffc_ & 8) sram_used_ = true;
    return true;
}

}  // namespace sms
