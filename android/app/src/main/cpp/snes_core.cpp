// ============================================================================
//  snes_core - sistema do Super Nintendo: cartucho, barramento, registradores da CPU, DMA/HDMA,
//  temporização das linhas, controle, save states e saída de som.
// ============================================================================
#include "snes_core.hpp"

#include <algorithm>
#include <cmath>

#include "audio_engine.hpp"

namespace snes {

namespace {
// Padrão de registradores do barramento B em cada modo de DMA (deslocamento a partir de BBAD)
const u8 kDmaPattern[8][4] = {
    {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}, {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
};
const u8 kDmaLen[8] = {1, 2, 2, 4, 4, 4, 2, 4};

constexpr int kRenderPoint = 88;     // ponto da linha em que ela é desenhada
constexpr int kRefreshPoint = 538;   // atualização da DRAM: a CPU para 40 ciclos
constexpr int kHdmaPoint = 1104;     // começo do HBlank: HDMA
constexpr int kHblankStart = 1096;

constexpr u32 kStateMagic = 0x53454E53u;   // "SNES"
constexpr u32 kStateVersion = 1;

inline u32 bgr555_to_abgr(u16 c) {
    u32 r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}
// Correção de cor de tela de TV antiga (leve): realça um pouco o contraste e mistura os canais
u32 tv_adjust(u32 abgr) {
    float r = (float)(abgr & 0xFF) / 255.0f, g = (float)((abgr >> 8) & 0xFF) / 255.0f, b = (float)((abgr >> 16) & 0xFF) / 255.0f;
    r = std::pow(r, 1.08f); g = std::pow(g, 1.08f); b = std::pow(b, 1.08f);
    const float rr = 0.92f * r + 0.06f * g + 0.02f * b;
    const float gg = 0.04f * r + 0.92f * g + 0.04f * b;
    const float bb = 0.02f * r + 0.06f * g + 0.92f * b;
    auto q = [](float v) { return (u32)std::clamp((int)std::lround(v * 255.0f), 0, 255); };
    return 0xFF000000u | (q(bb) << 16) | (q(gg) << 8) | q(rr);
}
}  // namespace

Snes::Snes() : cpu(*this) {
    build_color_lut();
}

// ---------------------------------------------------------------- cartucho
int Snes::score_header(u32 off) const {
    if (off + 0x40 > rom_.size()) return -100;
    const u8* h = &rom_[off];
    int score = 0;
    const u16 chk = (u16)(h[0x1E] | h[0x1F] << 8), cmp = (u16)(h[0x1C] | h[0x1D] << 8);
    if ((u16)(chk + cmp) == 0xFFFF) score += 4;
    const u8 map = h[0x15] & 0xEF;   // tira o bit de FastROM
    if (off == 0x7FC0 && map == 0x20) score += 3;
    if (off == 0xFFC0 && map == 0x21) score += 3;
    if (off == 0x40FFC0 && map == 0x25) score += 3;
    if (off == 0xFFC0 && map == 0x25) score += 1;   // ExHiROM pequena (cabeçalho só no lugar de HiROM)
    const u16 reset = (u16)(h[0x3C] | h[0x3D] << 8);
    if (reset >= 0x8000) score += 2; else score -= 4;
    // primeira instrução comum no reset
    const u32 ro = (off & ~0x7FFFu) + (reset & 0x7FFF);
    if (ro < rom_.size()) {
        const u8 op = rom_[ro];
        if (op == 0x78 || op == 0x18 || op == 0x38 || op == 0x9C || op == 0x4C || op == 0x5C || op == 0xC2 || op == 0xE2 || op == 0xA9)
            score += 2;
    }
    int printable = 0;
    for (int i = 0; i < 21; ++i) if (h[i] >= 0x20 && h[i] < 0x7F) ++printable;
    if (printable >= 18) score += 1;
    if (h[0x17] >= 0x07 && h[0x17] <= 0x0D) score += 1;   // tamanho da ROM plausível
    return score;
}

u32 Snes::mirror(u32 addr, u32 size) const {
    if (!size) return 0;
    u32 base = 0, mask = 1u << 23;
    while (addr >= size) {
        while (!(addr & mask)) mask >>= 1;
        addr -= mask;
        if (size > mask) { size -= mask; base += mask; }
        mask >>= 1;
    }
    return base + addr;
}

// Devolve o deslocamento na ROM, ou 0xFFFFFFFF se o endereço não é ROM.
u32 Snes::rom_addr(u32 bank, u32 addr) const {
    if (bank == 0x7E || bank == 0x7F) return 0xFFFFFFFFu;
    u32 off;
    switch (map_) {
    case LoROM:
        if (addr < 0x8000) {
            if (!(bank & 0x40)) return 0xFFFFFFFFu;
            if (!sram_.empty() && (bank & 0x7F) >= 0x70) return 0xFFFFFFFFu;
        }
        off = ((bank & 0x7F) << 15) | (addr & 0x7FFF);
        break;
    case HiROM:
        if (!(bank & 0x40) && addr < 0x8000) return 0xFFFFFFFFu;
        off = ((bank & 0x3F) << 16) | addr;
        break;
    default:   // ExHiROM
        if (!(bank & 0x40) && addr < 0x8000) return 0xFFFFFFFFu;
        off = ((bank & 0x3F) << 16) | addr;
        if (!(bank & 0x80)) off |= 0x400000;
        break;
    }
    return mirror(off, (u32)rom_.size());
}

bool Snes::load_rom(const u8* data, size_t size) {
    if (size < 0x8000) return false;
    // Cópias de "copiadoras" antigas têm 512 bytes de cabeçalho extra
    const size_t skip = ((size & 0x3FF) == 0x200) ? 0x200 : 0;
    rom_.assign(data + skip, data + size);
    // Completa até múltiplo de 32 KB (o espelhamento trabalha em blocos)
    if (rom_.size() & 0x7FFF) rom_.resize((rom_.size() + 0x7FFF) & ~(size_t)0x7FFF, 0xFF);

    const int lo = score_header(0x7FC0), hi = score_header(0xFFC0), ex = score_header(0x40FFC0);
    u32 hdr = 0x7FC0;
    map_ = LoROM;
    if (hi > lo) { map_ = HiROM; hdr = 0xFFC0; }
    if (ex > std::max(lo, hi) && rom_.size() > 0x400000) { map_ = ExHiROM; hdr = 0x40FFC0; }
    const u8* h = &rom_[hdr];
    title_.clear();
    for (int i = 0; i < 21; ++i) title_ += (h[i] >= 0x20 && h[i] < 0x7F) ? (char)h[i] : ' ';
    while (!title_.empty() && title_.back() == ' ') title_.pop_back();

    const u8 region = h[0x19];
    pal_ = region >= 0x02 && region <= 0x0C;
    const u8 sram_kb = h[0x18];
    size_t ssize = (sram_kb > 0 && sram_kb <= 0x08) ? ((size_t)0x400 << sram_kb) : 0;
    sram_.assign(ssize, 0xFF);
    sram_mask_ = ssize ? (u32)(ssize - 1) : 0;
    sram_dirty_ = false;

    lines_ = pal_ ? 312 : 262;
    apu.master_hz = pal_ ? 21281370 : 21477272;
    ppu.pal = pal_;
    build_pages();
    reset();
    return true;
}

void Snes::build_pages() {
    for (u32 b = 0; b < 256; ++b) {
        for (u32 p = 0; p < 16; ++p) {
            const u32 i = (b << 4) | p;
            const u32 addr = p << 12;
            rpage_[i] = nullptr; wpage_[i] = nullptr;
            if (b == 0x7E || b == 0x7F) {
                u8* w = &wram_[((b & 1) << 16) | addr];
                rpage_[i] = w; wpage_[i] = w;
                continue;
            }
            if (!(b & 0x40) && p < 2) {
                u8* w = &wram_[addr];
                rpage_[i] = w; wpage_[i] = w;
                continue;
            }
            const u32 off = rom_addr(b, addr);
            if (off != 0xFFFFFFFFu && off + 0x1000 <= rom_.size()) {
                // só se a página inteira de 4 KB for contínua na ROM
                if (rom_addr(b, addr + 0xFFF) == off + 0xFFF) rpage_[i] = &rom_[off];
            }
        }
    }
}

void Snes::load_save_data(const u8* d, size_t len) {
    if (sram_.empty()) return;
    std::memcpy(sram_.data(), d, std::min(len, sram_.size()));
    sram_dirty_ = false;
}

void Snes::reset() {
    wram_.fill(0x55);
    wram_addr_ = 0; mdr_ = 0;
    nmitimen_ = 0; wrio_ = 0xFF; wrmpya_ = 0xFF; memsel_ = 0;
    wrdiv_ = 0xFFFF; rddiv_ = 0; rdmpy_ = 0; htime_ = 0x1FF; vtime_ = 0x1FF;
    nmi_flag_ = irq_flag_ = false; autojoy_busy_until_ = 0;
    std::memset(joy_, 0, sizeof(joy_));
    joy_shift_ = 0; joy_strobe_ = false;
    for (auto& d : dma_) d = Dma{};
    hdmaen_ = 0;
    master_ = 0; hpos_ = 0; vpos_ = 0; apu_pending_ = 0;
    hdma_line_done_ = render_line_done_ = refresh_done_ = false;
    frame_done_ = false; in_vblank_ = false;
    ppu.reset();
    ppu.vram_writable = true;
    apu.reset();
    resamp_pos_ = 0.0;
    prev_l_ = prev_r_ = curr_l_ = curr_r_ = 0.0f;
    bq_z1_l_ = bq_z2_l_ = bq_z1_r_ = bq_z2_r_ = 0.0f;
    dc_in_l_ = dc_in_r_ = dc_out_l_ = dc_out_r_ = 0.0f;
    fb_.fill(0xFF000000u);
    cpu.reset();
}

// ---------------------------------------------------------------- tempo
int Snes::access_speed(u32 a) const {
    const u32 bank = a >> 16, addr = a & 0xFFFF;
    if (bank & 0x40) {
        if (bank >= 0xC0) return (memsel_ & 1) ? 6 : 8;
        return 8;
    }
    if (addr & 0x8000) return ((bank & 0x80) && (memsel_ & 1)) ? 6 : 8;
    if (addr < 0x2000) return 8;
    if (addr < 0x4000) return 6;
    if (addr < 0x4200) return 12;
    if (addr < 0x6000) return 6;
    return 8;
}

void Snes::check_irq_point(int from, int to) {
    const int mode = (nmitimen_ >> 4) & 3;
    if (mode == 0 || mode == 2) return;   // sem IRQ horizontal (o vertical é tratado em new_line)
    if (mode == 3 && vpos_ != vtime_) return;
    const int t = htime_ * 4 + 14;
    if (from < t && t <= to) { irq_flag_ = true; cpu.irq_line = true; }
}

void Snes::tick(int c) {
    const int from = hpos_;
    hpos_ += c;
    master_ += (u64)c;
    apu_pending_ += c;
    if (!render_line_done_ && hpos_ >= kRenderPoint) {
        render_line_done_ = true;
        if (vpos_ >= 1 && vpos_ <= kScreenH && !skip_render_) ppu.render_line(vpos_, &fb_[(vpos_ - 1) * kScreenW]);
    }
    if (nmitimen_ & 0x10) check_irq_point(from, std::min(hpos_, kCyclesPerLine));
    if (!refresh_done_ && hpos_ >= kRefreshPoint) {
        refresh_done_ = true;
        tick(40);
        return;
    }
    if (!hdma_line_done_ && hpos_ >= kHdmaPoint) {
        hdma_line_done_ = true;
        const int vdisp = ppu.overscan() ? 240 : 225;
        if (vpos_ <= vdisp - 1 && hdmaen_) hdma_run();
    }
    while (hpos_ >= kCyclesPerLine) {
        hpos_ -= kCyclesPerLine;
        new_line();
    }
}

void Snes::new_line() {
    ++vpos_;
    hdma_line_done_ = render_line_done_ = refresh_done_ = false;
    if (vpos_ >= lines_) {
        vpos_ = 0;
        frame_done_ = true;
        in_vblank_ = false;
        nmi_flag_ = false;
        ppu.frame_start();
        ppu.vram_writable = ppu.force_blank();
        hdma_init();
    }
    const int vdisp = ppu.overscan() ? 240 : 225;
    if (vpos_ == vdisp) {
        in_vblank_ = true;
        nmi_flag_ = true;
        if (nmitimen_ & 0x80) cpu.nmi_line = true;
        if (!ppu.force_blank()) ppu.reload_oam_address();
        if (nmitimen_ & 1) {
            // Leitura automática do controle (leva ~3 linhas; o resultado fica pronto já)
            joy_[0] = (u16)(keys_ & 0xFFF0);
            joy_[1] = joy_[2] = joy_[3] = 0;
            autojoy_busy_until_ = master_ + 4224;
        }
    }
    ppu.vram_writable = in_vblank_ || ppu.force_blank();
    // IRQ vertical: no começo da linha VTIME
    const int mode = (nmitimen_ >> 4) & 3;
    if (mode == 2 && vpos_ == vtime_) { irq_flag_ = true; cpu.irq_line = true; }
    if (nmitimen_ & 0x10) check_irq_point(-1, hpos_);
    // O som acompanha linha a linha
    apu.run(apu_pending_);
    apu_pending_ = 0;
}

// ---------------------------------------------------------------- barramento
u8 Snes::read(u32 a) {
    tick(access_speed(a));
    const u8* p = rpage_[a >> 12];
    if (p) { mdr_ = p[a & 0xFFF]; return mdr_; }
    mdr_ = read_slow(a);
    return mdr_;
}

void Snes::write(u32 a, u8 v) {
    tick(access_speed(a));
    mdr_ = v;
    u8* p = wpage_[a >> 12];
    if (p) { p[a & 0xFFF] = v; return; }
    write_slow(a, v);
}

u8 Snes::read_slow(u32 a) {
    const u32 bank = a >> 16, addr = a & 0xFFFF;
    if (!(bank & 0x40)) {
        if (addr >= 0x2100 && addr < 0x2200) return read_bbus((u8)addr);
        if (addr == 0x4016) {
            u8 bit = (u8)((joy_shift_ >> 15) & 1);
            if (!joy_strobe_) joy_shift_ = (joy_shift_ << 1) | 1;
            else joy_shift_ = keys_;
            return (u8)((mdr_ & 0xFC) | bit);
        }
        if (addr == 0x4017) return (u8)((mdr_ & 0xE0) | 0x1C);
        if (addr >= 0x4200 && addr < 0x4220) return read_io((u16)addr);
        if (addr >= 0x4300 && addr < 0x4380) {
            const Dma& d = dma_[(addr >> 4) & 7];
            switch (addr & 0xF) {
            case 0x0: return d.ctrl;
            case 0x1: return d.bbad;
            case 0x2: return (u8)d.a1t;
            case 0x3: return (u8)(d.a1t >> 8);
            case 0x4: return d.a1b;
            case 0x5: return (u8)d.das;
            case 0x6: return (u8)(d.das >> 8);
            case 0x7: return d.dasb;
            case 0x8: return (u8)d.a2a;
            case 0x9: return (u8)(d.a2a >> 8);
            case 0xA: return d.nltr;
            case 0xB: case 0xF: return d.unused;
            }
            return mdr_;
        }
    }
    // SRAM
    if (!sram_.empty()) {
        if (map_ == LoROM && (bank & 0x7F) >= 0x70 && (bank & 0x7F) < 0x7E && addr < 0x8000)
            return sram_[(((bank & 0xF) << 15) | addr) & sram_mask_];
        if (map_ != LoROM && (bank & 0x7F) >= 0x20 && (bank & 0x7F) < 0x40 && addr >= 0x6000 && addr < 0x8000)
            return sram_[(((bank & 0x1F) << 13) | (addr - 0x6000)) & sram_mask_];
    }
    const u32 off = rom_addr(bank, addr);
    if (off != 0xFFFFFFFFu && off < rom_.size()) return rom_[off];
    return mdr_;
}

void Snes::write_slow(u32 a, u8 v) {
    const u32 bank = a >> 16, addr = a & 0xFFFF;
    if (!(bank & 0x40)) {
        if (addr >= 0x2100 && addr < 0x2200) { write_bbus((u8)addr, v); return; }
        if (addr == 0x4016) {
            const bool s = v & 1;
            if (s) joy_shift_ = keys_;
            joy_strobe_ = s;
            return;
        }
        if (addr >= 0x4200 && addr < 0x4220) { write_io((u16)addr, v); return; }
        if (addr >= 0x4300 && addr < 0x4380) {
            Dma& d = dma_[(addr >> 4) & 7];
            switch (addr & 0xF) {
            case 0x0: d.ctrl = v; break;
            case 0x1: d.bbad = v; break;
            case 0x2: d.a1t = (u16)((d.a1t & 0xFF00) | v); break;
            case 0x3: d.a1t = (u16)((d.a1t & 0x00FF) | (v << 8)); break;
            case 0x4: d.a1b = v; break;
            case 0x5: d.das = (u16)((d.das & 0xFF00) | v); break;
            case 0x6: d.das = (u16)((d.das & 0x00FF) | (v << 8)); break;
            case 0x7: d.dasb = v; break;
            case 0x8: d.a2a = (u16)((d.a2a & 0xFF00) | v); break;
            case 0x9: d.a2a = (u16)((d.a2a & 0x00FF) | (v << 8)); break;
            case 0xA: d.nltr = v; break;
            case 0xB: case 0xF: d.unused = v; break;
            }
            return;
        }
    }
    if (!sram_.empty()) {
        u32 o = 0xFFFFFFFFu;
        if (map_ == LoROM && (bank & 0x7F) >= 0x70 && (bank & 0x7F) < 0x7E && addr < 0x8000)
            o = (((bank & 0xF) << 15) | addr) & sram_mask_;
        else if (map_ != LoROM && (bank & 0x7F) >= 0x20 && (bank & 0x7F) < 0x40 && addr >= 0x6000 && addr < 0x8000)
            o = (((bank & 0x1F) << 13) | (addr - 0x6000)) & sram_mask_;
        if (o != 0xFFFFFFFFu) {
            if (sram_[o] != v) { sram_[o] = v; sram_dirty_ = true; }
            return;
        }
    }
}

u8 Snes::read_bbus(u8 reg) {
    if (reg >= 0x40 && reg < 0x80) {
        apu.run(apu_pending_);
        apu_pending_ = 0;
        return apu.cpu_read(reg & 3);
    }
    if (reg == 0x80) {
        const u8 v = wram_[wram_addr_];
        wram_addr_ = (wram_addr_ + 1) & 0x1FFFF;
        return v;
    }
    if (reg == 0x37) {
        if (wrio_ & 0x80) ppu.latch_counters(hpos_ >> 2, vpos_);
        return mdr_;
    }
    if (reg >= 0x34 && reg < 0x40) return ppu.read(reg, mdr_);
    return mdr_;
}

void Snes::write_bbus(u8 reg, u8 v) {
    if (reg < 0x34) { ppu.write(reg, v); if (reg == 0x00) ppu.vram_writable = in_vblank_ || ppu.force_blank(); return; }
    if (reg >= 0x40 && reg < 0x80) {
        apu.run(apu_pending_);
        apu_pending_ = 0;
        apu.cpu_write(reg & 3, v);
        return;
    }
    switch (reg) {
    case 0x80: wram_[wram_addr_] = v; wram_addr_ = (wram_addr_ + 1) & 0x1FFFF; break;
    case 0x81: wram_addr_ = (wram_addr_ & 0x1FF00) | v; break;
    case 0x82: wram_addr_ = (wram_addr_ & 0x100FF) | ((u32)v << 8); break;
    case 0x83: wram_addr_ = (wram_addr_ & 0x0FFFF) | ((u32)(v & 1) << 16); break;
    }
}

u8 Snes::read_io(u16 a) {
    switch (a) {
    case 0x4210: {
        const u8 v = (u8)((nmi_flag_ ? 0x80 : 0) | (mdr_ & 0x70) | 0x02);
        nmi_flag_ = false;
        return v;
    }
    case 0x4211: {
        const u8 v = (u8)((irq_flag_ ? 0x80 : 0) | (mdr_ & 0x7F));
        irq_flag_ = false;
        cpu.irq_line = false;
        return v;
    }
    case 0x4212: {
        u8 v = (u8)(mdr_ & 0x3E);
        if (in_vblank_) v |= 0x80;
        if (hpos_ >= kHblankStart || hpos_ < 4) v |= 0x40;
        if (master_ < autojoy_busy_until_) v |= 0x01;
        return v;
    }
    case 0x4213: return wrio_;
    case 0x4214: return (u8)rddiv_;
    case 0x4215: return (u8)(rddiv_ >> 8);
    case 0x4216: return (u8)rdmpy_;
    case 0x4217: return (u8)(rdmpy_ >> 8);
    case 0x4218: return (u8)joy_[0];
    case 0x4219: return (u8)(joy_[0] >> 8);
    case 0x421A: return (u8)joy_[1];
    case 0x421B: return (u8)(joy_[1] >> 8);
    case 0x421C: return (u8)joy_[2];
    case 0x421D: return (u8)(joy_[2] >> 8);
    case 0x421E: return (u8)joy_[3];
    case 0x421F: return (u8)(joy_[3] >> 8);
    }
    return mdr_;
}

void Snes::write_io(u16 a, u8 v) {
    switch (a) {
    case 0x4200: {
        const u8 old = nmitimen_;
        nmitimen_ = v;
        if (!(v & 0x30)) { irq_flag_ = false; cpu.irq_line = false; }
        // Ligar a NMI no meio do VBlank (com a flag ainda ativa) dispara a NMI na hora
        if ((v & 0x80) && !(old & 0x80) && nmi_flag_) cpu.nmi_line = true;
    } break;
    case 0x4201:
        if ((wrio_ & 0x80) && !(v & 0x80)) ppu.latch_counters(hpos_ >> 2, vpos_);
        wrio_ = v;
        break;
    case 0x4202: wrmpya_ = v; break;
    case 0x4203: rdmpy_ = (u16)(wrmpya_ * v); rddiv_ = v; break;
    case 0x4204: wrdiv_ = (u16)((wrdiv_ & 0xFF00) | v); break;
    case 0x4205: wrdiv_ = (u16)((wrdiv_ & 0x00FF) | (v << 8)); break;
    case 0x4206:
        if (v == 0) { rddiv_ = 0xFFFF; rdmpy_ = wrdiv_; }
        else { rddiv_ = (u16)(wrdiv_ / v); rdmpy_ = (u16)(wrdiv_ % v); }
        break;
    case 0x4207: htime_ = (u16)((htime_ & 0x100) | v); break;
    case 0x4208: htime_ = (u16)((htime_ & 0x0FF) | ((v & 1) << 8)); break;
    case 0x4209: vtime_ = (u16)((vtime_ & 0x100) | v); break;
    case 0x420A: vtime_ = (u16)((vtime_ & 0x0FF) | ((v & 1) << 8)); break;
    case 0x420B: if (v) run_dma(v); break;
    case 0x420C: hdmaen_ = v; break;
    case 0x420D: memsel_ = v & 1; break;
    }
}

// ---------------------------------------------------------------- DMA / HDMA
// Acesso do lado A durante o DMA: não passa pelos registradores do barramento B nem do DMA.
u8 Snes::dma_read_a(u32 a) {
    const u32 bank = a >> 16, addr = a & 0xFFFF;
    if (!(bank & 0x40) && ((addr >= 0x2100 && addr < 0x2200) || (addr >= 0x4300 && addr < 0x4380) ||
                           addr == 0x420B || addr == 0x420C)) return mdr_;
    const u8* p = rpage_[a >> 12];
    if (p) return p[a & 0xFFF];
    return read_slow(a);
}
void Snes::dma_write_a(u32 a, u8 v) {
    const u32 bank = a >> 16, addr = a & 0xFFFF;
    if (!(bank & 0x40) && ((addr >= 0x2100 && addr < 0x2200) || (addr >= 0x4300 && addr < 0x4380) ||
                           addr == 0x420B || addr == 0x420C)) return;
    u8* p = wpage_[a >> 12];
    if (p) { p[a & 0xFFF] = v; return; }
    write_slow(a, v);
}

void Snes::run_dma(u8 mask) {
    tick(8);
    for (int ch = 0; ch < 8; ++ch) {
        if (!(mask & (1 << ch))) continue;
        Dma& d = dma_[ch];
        tick(8);
        const int mode = d.ctrl & 7;
        const bool to_a = d.ctrl & 0x80;
        const int step = (d.ctrl & 0x08) ? 0 : ((d.ctrl & 0x10) ? -1 : 1);
        int i = 0;
        do {
            const u32 a = ((u32)d.a1b << 16) | d.a1t;
            const u8 b = (u8)(d.bbad + kDmaPattern[mode][i & 3]);
            tick(8);
            if (!to_a) {
                const u8 v = dma_read_a(a);
                // WRAM -> $2180 (WRAM) não funciona no console
                if (!(b == 0x80 && ((a & 0xFE0000) == 0x7E0000 || (!(a & 0x400000) && (a & 0xFFFF) < 0x2000))))
                    write_bbus(b, v);
            } else {
                dma_write_a(a, read_bbus(b));
            }
            d.a1t = (u16)(d.a1t + step);
            d.das = (u16)(d.das - 1);
            ++i;
        } while (d.das != 0);
    }
}

void Snes::hdma_init() {
    for (int ch = 0; ch < 8; ++ch) {
        Dma& d = dma_[ch];
        d.hdma_done = false;
        d.hdma_do = false;
        if (!(hdmaen_ & (1 << ch))) continue;
        d.a2a = d.a1t;
        d.nltr = dma_read_a(((u32)d.a1b << 16) | d.a2a); d.a2a++;
        if (d.ctrl & 0x40) {
            u16 l = dma_read_a(((u32)d.a1b << 16) | d.a2a); d.a2a++;
            u16 h = dma_read_a(((u32)d.a1b << 16) | d.a2a); d.a2a++;
            d.das = (u16)(l | h << 8);
        }
        if (d.nltr == 0) d.hdma_done = true;
        d.hdma_do = true;
        tick(8);
    }
}

void Snes::hdma_run() {
    bool any = false;
    for (int ch = 0; ch < 8; ++ch) if ((hdmaen_ & (1 << ch)) && !dma_[ch].hdma_done) any = true;
    if (!any) return;
    tick(18);
    for (int ch = 0; ch < 8; ++ch) {
        Dma& d = dma_[ch];
        if (!(hdmaen_ & (1 << ch)) || d.hdma_done) continue;
        tick(8);
        const int mode = d.ctrl & 7;
        const bool indirect = d.ctrl & 0x40;
        const bool to_a = d.ctrl & 0x80;
        if (d.hdma_do) {
            for (int i = 0; i < kDmaLen[mode]; ++i) {
                u32 a;
                if (indirect) { a = ((u32)d.dasb << 16) | d.das; d.das++; }
                else { a = ((u32)d.a1b << 16) | d.a2a; d.a2a++; }
                const u8 b = (u8)(d.bbad + kDmaPattern[mode][i]);
                tick(8);
                if (!to_a) write_bbus(b, dma_read_a(a));
                else dma_write_a(a, read_bbus(b));
            }
        }
        d.nltr--;
        d.hdma_do = d.nltr & 0x80;
        if (!(d.nltr & 0x7F)) {
            d.nltr = dma_read_a(((u32)d.a1b << 16) | d.a2a); d.a2a++;
            tick(8);
            if (indirect) {
                u16 l = dma_read_a(((u32)d.a1b << 16) | d.a2a); d.a2a++;
                u16 h = dma_read_a(((u32)d.a1b << 16) | d.a2a); d.a2a++;
                d.das = (u16)(l | h << 8);
                tick(16);
            }
            if (d.nltr == 0) d.hdma_done = true;
            d.hdma_do = true;
        }
    }
}

// ---------------------------------------------------------------- quadro
void Snes::build_color_lut() {
    for (int i = 0; i < 32768; ++i) {
        const u32 c = bgr555_to_abgr((u16)i);
        color_lut_[i] = lcd_on_ ? tv_adjust(c) : c;
    }
    ppu.color_lut = color_lut_.data();
}

void Snes::run_frame(AudioEngine* audio, bool mute, float vol, bool skipRender) {
    const bool want = lcd_req_.load(std::memory_order_relaxed);
    if (want != lcd_on_) { lcd_on_ = want; build_color_lut(); }
    skip_render_ = skipRender;
    frame_done_ = false;
    // Limite de segurança: no máximo ~1,5 quadro de ciclos (se a CPU travar num STP, o quadro termina igual)
    const u64 limit = master_ + (u64)kCyclesPerLine * lines_ * 3 / 2;
    while (!frame_done_ && master_ < limit) cpu.step();
    if (!cheats_.empty()) apply_cheats();
    apu.run(apu_pending_);
    apu_pending_ = 0;
    flush_audio(audio, mute, vol);
}

// Pega as amostras de 32 kHz do APU, filtra (como no GBA) e reamostra para a taxa do aparelho.
void Snes::flush_audio(AudioEngine* audio, bool mute, float vol) {
    const int n = apu.sample_count;
    apu.sample_count = 0;
    if (audio_tap) audio_tap->insert(audio_tap->end(), apu.samples, apu.samples + n * 2);
    if (!audio || mute) return;
    const int sr = audio->sampleRate();
    double step = 32000.0 / (double)sr; // o APU daqui gera 32000 amostras/s (1,024 MHz / 32)
    step *= audio->rateCorrection();
    for (int i = 0; i < n; ++i) {
        float sL = apu.samples[i * 2] / 32768.0f, sR = apu.samples[i * 2 + 1] / 32768.0f;
        float fL = sL, fR = sR;
        if (audio_filter_ != 2) {
            // Butterworth 2ª ordem @ 32 kHz: 0 = Nítido (~10 kHz), 1 = Suave (~6 kHz)
            const float b0 = (audio_filter_ == 1) ? 0.200138f : 0.391336f;
            const float b1 = 2.0f * b0, b2 = b0;
            const float a1 = (audio_filter_ == 1) ? -0.369527f : 0.369527f;
            const float a2 = (audio_filter_ == 1) ? 0.195816f : 0.195816f;
            fL = b0 * sL + bq_z1_l_;
            bq_z1_l_ = b1 * sL - a1 * fL + bq_z2_l_;
            bq_z2_l_ = b2 * sL - a2 * fL;
            fR = b0 * sR + bq_z1_r_;
            bq_z1_r_ = b1 * sR - a1 * fR + bq_z2_r_;
            bq_z2_r_ = b2 * sR - a2 * fR;
        }
        prev_l_ = curr_l_; prev_r_ = curr_r_;
        curr_l_ = fL; curr_r_ = fR;
        while (resamp_pos_ < 1.0) {
            const float t = (float)resamp_pos_;
            const float inL = (prev_l_ + (curr_l_ - prev_l_) * t) * vol;
            const float inR = (prev_r_ + (curr_r_ - prev_r_) * t) * vol;
            const float l = inL - dc_in_l_ + 0.9985f * dc_out_l_;
            const float r = inR - dc_in_r_ + 0.9985f * dc_out_r_;
            dc_in_l_ = inL; dc_out_l_ = l;
            dc_in_r_ = inR; dc_out_r_ = r;
            audio->pushSample(l, r);
            resamp_pos_ += step;
        }
        resamp_pos_ -= 1.0;
    }
}

// ---------------------------------------------------------------- trapaças
// Formatos aceitos: Pro Action Replay "7E0DBE05" (endereço de 6 dígitos + valor) e Game Genie
// "DD62-6DB4" (decodificado para um endereço da ROM).
void Snes::set_cheats(const std::vector<std::string>& codes) {
    cheats_.clear();
    auto hexval = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (const std::string& raw : codes) {
        std::string s;
        for (char c : raw) if (c != '-' && c != ' ' && c != ':') s += c;
        if (s.size() != 8) continue;
        const bool gg = (raw.find('-') != std::string::npos);
        if (!gg) {
            u32 v = 0; bool ok = true;
            for (char c : s) { int h = hexval(c); if (h < 0) { ok = false; break; } v = (v << 4) | (u32)h; }
            if (!ok) continue;
            const u32 addr = v >> 8;
            const u8 val = (u8)v;
            const bool rom = rom_addr(addr >> 16, addr & 0xFFFF) != 0xFFFFFFFFu;
            cheats_.push_back({addr, val, rom});
        } else {
            // Game Genie: troca de letras e embaralhamento dos bits do endereço
            static const char kGG[] = "DF4709156BC8A23E";
            u32 v = 0; bool ok = true;
            for (char c : s) {
                const char up = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
                const char* p = std::strchr(kGG, up);
                if (!p || !*p) { ok = false; break; }
                v = (v << 4) | (u32)(p - kGG);
            }
            if (!ok) continue;
            const u8 val = (u8)(v >> 24);
            // bits como vêm no código: ijklqrst opabcduv wxefghmn; endereço real: abcdefgh ijklmnop qrstuvwx
            static const char kSrc[] = "ijklqrstopabcduvwxefghmn";
            u32 addr = 0;
            for (int i = 0; i < 24; ++i) {
                if (!((v >> (23 - i)) & 1)) continue;
                addr |= 1u << (23 - (kSrc[i] - 'a'));
            }
            cheats_.push_back({addr, val, true});
        }
    }
}

void Snes::apply_cheats() {
    for (const Cheat& c : cheats_) {
        const u32 bank = c.addr >> 16, addr = c.addr & 0xFFFF;
        if (c.rom) {
            const u32 off = rom_addr(bank, addr);
            if (off < rom_.size()) rom_[off] = c.val;
        } else if (bank == 0x7E || bank == 0x7F) {
            wram_[((bank & 1) << 16) | addr] = c.val;
        } else if (!(bank & 0x40) && addr < 0x2000) {
            wram_[addr] = c.val;
        } else {
            write_slow(c.addr, c.val);
        }
    }
}

// ---------------------------------------------------------------- save state
void Snes::save_state_into(std::vector<u8>& out) const {
    out.clear();
    out.reserve(0x40000);
    auto put = [&](const void* p, size_t n) { const u8* b = (const u8*)p; out.insert(out.end(), b, b + n); };
    const u32 hdr[2] = {kStateMagic, kStateVersion};
    put(hdr, sizeof(hdr));
    put(wram_.data(), wram_.size());
    const u32 ss = (u32)sram_.size();
    put(&ss, 4);
    put(sram_.data(), sram_.size());
    put(&sys_begin_, (size_t)((const u8*)&sys_end_ - (const u8*)&sys_begin_));
    put(dma_, sizeof(dma_));
    cpu.serialize(out);
    ppu.serialize(out);
    apu.serialize(out);
}

std::vector<u8> Snes::save_state() const {
    std::vector<u8> v;
    save_state_into(v);
    return v;
}

bool Snes::load_state(const u8* data, size_t len) {
    size_t pos = 0;
    auto get = [&](void* p, size_t n) { if (pos + n > len) return false; std::memcpy(p, data + pos, n); pos += n; return true; };
    u32 hdr[2];
    if (!get(hdr, sizeof(hdr)) || hdr[0] != kStateMagic || hdr[1] != kStateVersion) return false;
    if (!get(wram_.data(), wram_.size())) return false;
    u32 ss = 0;
    if (!get(&ss, 4) || ss != sram_.size() || !get(sram_.data(), ss)) return false;
    if (!get(&sys_begin_, (size_t)((const u8*)&sys_end_ - (const u8*)&sys_begin_))) return false;
    if (!get(dma_, sizeof(dma_))) return false;
    if (!cpu.deserialize(data, len, pos)) return false;
    if (!ppu.deserialize(data, len, pos)) return false;
    if (!apu.deserialize(data, len, pos)) return false;
    ppu.color_lut = color_lut_.data();
    return true;
}

}  // namespace snes
