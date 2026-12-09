// ============================================================================
//  snes_apu - som do Super Nintendo: SPC700 + DSP (S-DSP)
//
//  DSP: 8 vozes com amostras BRR, interpolação gaussiana (tabela calculada aqui), envelope
//  ADSR/GAIN, ruído, modulação de pitch e eco com filtro FIR de 8 coeficientes. Uma amostra
//  estéreo a cada 32 ciclos do SPC700 (32 kHz).
//
//  O carregador de inicialização (IPL) do SPC700 é emulado em C++ (mesmo protocolo de envio
//  pelas portas $2140-$2143), sem embutir o programa da ROM original.
// ============================================================================
#include "snes_core.hpp"

#include <algorithm>
#include <cmath>

namespace snes {

namespace {
// Períodos (em amostras) de cada taxa de envelope/ruído e a defasagem de cada um no contador global.
constexpr int kCounterRange = 2048 * 5 * 3;
const int kRates[32] = {
    kCounterRange + 1, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
    64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1,
};
const int kRateOffsets[32] = {
    1, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
    0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 0, 0,
};
inline int clamp16(int v) { return v < -32768 ? -32768 : (v > 32767 ? 32767 : v); }

enum { kRelease = 0, kAttack = 1, kDecay = 2, kSustain = 3 };
// Registradores globais do DSP
enum : u8 { MVOLL = 0x0C, MVOLR = 0x1C, EVOLL = 0x2C, EVOLR = 0x3C, KON = 0x4C, KOFF = 0x5C, FLG = 0x6C,
            ENDX = 0x7C, EFB = 0x0D, PMON = 0x2D, NON = 0x3D, EON = 0x4D, DIR = 0x5D, ESA = 0x6D, EDL = 0x7D };
}  // namespace

void Apu::init_tables() {
    // Interpolação gaussiana: 4 pesos para cada fração (0..255) entre a 2ª e a 3ª amostra.
    // Curva de Gauss com o mesmo "abafado" do console (o vizinho pesa ~28% do centro).
    const double sigma = 0.631;
    for (int f = 0; f < 256; ++f) {
        const double t = f / 256.0;
        const double d[4] = {1.0 + t, t, 1.0 - t, 2.0 - t};
        double w[4], sum = 0;
        for (int i = 0; i < 4; ++i) { w[i] = std::exp(-d[i] * d[i] / (2 * sigma * sigma)); sum += w[i]; }
        for (int i = 0; i < 4; ++i) gauss_[f][i] = (s16)std::lround(w[i] / sum * 2040.0);
    }
}

void Apu::reset() {
    ram.fill(0);
    for (int i = 0; i < 0x10000; i += 64) std::fill(ram.begin() + i + 32, ram.begin() + i + 64, 0xFF);   // padrão do console
    spc.A = spc.X = spc.Y = 0; spc.SP = 0xEF; spc.PSW = 0x02; spc.PC = 0xFFC0; spc.halted = false;
    std::memset(in_, 0, sizeof(in_)); std::memset(out_, 0, sizeof(out_));
    control_ = 0xB0; dsp_addr_ = 0;
    std::memset(timer_target_, 0, sizeof(timer_target_)); std::memset(timer_div_, 0, sizeof(timer_div_));
    std::memset(timer_out_, 0, sizeof(timer_out_)); std::memset(timer_acc_, 0, sizeof(timer_acc_));
    cycle_acc_ = 0; ipl_state_ = 0; ipl_y_ = 0;
    std::memset(dsp_regs_, 0, sizeof(dsp_regs_));
    dsp_regs_[FLG] = 0xE0;
    for (auto& v : v_) v = Voice{};
    noise_ = 0x4000; counter_ = 0; echo_pos_ = 0; echo_len_ = 0;
    std::memset(echo_hist_, 0, sizeof(echo_hist_)); echo_hist_pos_ = 0;
    kon_latch_ = 0; endx_ = 0; every_other_ = false;
    frac_ = 0; budget_ = 0; sample_count = 0;
}

// ---------------------------------------------------------------- execução
void Apu::run(int master_cycles) {
    if (master_cycles <= 0) return;
    frac_ += (s64)master_cycles * 1024000;
    const s64 n = frac_ / master_hz;
    frac_ -= n * master_hz;
    budget_ += (int)n;
    while (budget_ > 0) {
        int c;
        if (ipl_enabled() && spc.PC >= 0xFFC0) c = ipl_step();
        else c = spc.step();
        tick(c);
        budget_ -= c;
    }
}

void Apu::tick(int c) {
    for (int i = 0; i < 3; ++i) {
        const int period = (i < 2) ? 128 : 16;
        timer_acc_[i] += c;
        while (timer_acc_[i] >= period) {
            timer_acc_[i] -= period;
            if (!(control_ & (1 << i))) continue;
            if (++timer_div_[i] == timer_target_[i]) {
                timer_div_[i] = 0;
                timer_out_[i] = (u8)((timer_out_[i] + 1) & 15);
            }
        }
    }
    cycle_acc_ += c;
    while (cycle_acc_ >= 32) {
        cycle_acc_ -= 32;
        dsp_sample();
    }
}

// IPL em C++. Protocolo (o mesmo do console):
//   1) zera $01-$EF, põe S=$EF e responde $AA/$BB nas portas 0/1;
//   2) espera $CC na porta 0; o endereço de destino vem nas portas 2/3;
//   3) porta 1 != 0: recebe bytes (valor na porta 1, índice na porta 0, ecoado de volta);
//      um índice "pulado" começa um novo bloco; porta 1 == 0: salta para o endereço.
int Apu::ipl_step() {
    if (ipl_state_ == 0) {
        // Entrada no IPL (reset ou salto do programa para $FFC0)
        if (spc.PC <= 0xFFC5) {
            for (int a = 0x01; a <= 0xEF; ++a) ram[a] = 0;
            spc.SP = 0xEF;
            spc.X = 0; spc.A = 0;
        }
        out_[0] = 0xAA; out_[1] = 0xBB;
        ram[0xF4] = 0xAA; ram[0xF5] = 0xBB;
        ipl_state_ = 1;
        spc.PC = 0xFFCF;
        return 1200;
    }
    switch (ipl_state_) {
    case 1:   // espera o $CC
        if (in_[0] != 0xCC) return 8;
        ipl_state_ = 2;
        return 4;
    case 2: {  // comando: endereço nas portas 2/3, porta 1 = transferir (!= 0) ou executar (0)
        ram[0x00] = in_[2]; ram[0x01] = in_[3];
        const u8 kick = in_[0], cmd = in_[1];
        out_[0] = kick;
        if (cmd != 0) {
            ipl_state_ = 3;
            spc.A = kick;
            return 12;
        }
        // Executa: A = X = Y = 0, salta para o endereço
        spc.A = 0; spc.X = 0; spc.Y = 0;
        spc.PSW = (u8)((spc.PSW & ~0x80) | 0x02);
        spc.PC = (u16)(ram[0x00] | ram[0x01] << 8);
        ipl_state_ = 0;
        return 12;
    }
    case 3:   // espera o índice 0 do primeiro byte
        if (in_[0] != 0) return 8;
        ipl_y_ = 0;
        ipl_state_ = 4;
        return 4;
    case 4: {  // recebendo bytes
        const u8 idx = in_[0];
        if (idx == ipl_y_) {
            const u8 b = in_[1];
            out_[0] = ipl_y_;
            const u16 dst = (u16)((ram[0x00] | ram[0x01] << 8) + ipl_y_);
            write(dst, b);
            ++ipl_y_;
            if (ipl_y_ == 0) ram[0x01]++;
            spc.Y = ipl_y_;
            return 12;
        }
        if ((u8)(ipl_y_ - idx) & 0x80) {   // índice à frente: novo comando
            ipl_state_ = 2;
            return 6;
        }
        return 8;
    }
    }
    ipl_state_ = 0;
    return 2;
}

// ---------------------------------------------------------------- barramento do SPC700
u8 Apu::read(u16 a) {
    if ((a & 0xFFF0) == 0x00F0) {
        switch (a) {
        case 0xF2: return dsp_addr_;
        case 0xF3: {
            const u8 r = dsp_addr_ & 0x7F;
            if (r == ENDX) return endx_;
            return dsp_regs_[r];
        }
        case 0xF4: case 0xF5: case 0xF6: case 0xF7: return in_[a - 0xF4];
        case 0xF8: case 0xF9: return ram[a];
        case 0xFD: case 0xFE: case 0xFF: {
            const u8 v = timer_out_[a - 0xFD];
            timer_out_[a - 0xFD] = 0;
            return v;
        }
        }
        return 0;
    }
    return ram[a];
}

void Apu::write(u16 a, u8 v) {
    if ((a & 0xFFF0) == 0x00F0) {
        switch (a) {
        case 0xF1:
            for (int i = 0; i < 3; ++i) {
                if ((v & (1 << i)) && !(control_ & (1 << i))) { timer_div_[i] = 0; timer_out_[i] = 0; }
            }
            if (v & 0x10) { in_[0] = 0; in_[1] = 0; }
            if (v & 0x20) { in_[2] = 0; in_[3] = 0; }
            control_ = v;
            break;
        case 0xF2: dsp_addr_ = v; break;
        case 0xF3: if (!(dsp_addr_ & 0x80)) dsp_write(dsp_addr_, v); break;
        case 0xF4: case 0xF5: case 0xF6: case 0xF7: out_[a - 0xF4] = v; break;
        case 0xFA: case 0xFB: case 0xFC: timer_target_[a - 0xFA] = v; break;
        }
    }
    ram[a] = v;
}

// ---------------------------------------------------------------- DSP
void Apu::dsp_write(u8 a, u8 v) {
    a &= 0x7F;
    dsp_regs_[a] = v;
    if (a == KON) kon_latch_ |= v;
    else if (a == ENDX) endx_ = 0;
}

bool Apu::rate_tick(int rate) const {
    return ((unsigned)counter_ + kRateOffsets[rate]) % kRates[rate] == 0;
}

void Apu::decode_brr(Voice& v) {
    const u16 a = (u16)(v.brr_addr + v.brr_off);
    const int nybbles = (ram[a] << 8) | ram[(u16)(a + 1)];
    const int header = v.brr_header;
    const int shift = header >> 4;
    const int filter = header & 0x0C;
    for (int i = 0; i < 4; ++i) {
        int s = (s16)(nybbles << (i * 4)) >> 12;   // nibble com sinal
        s = (s << shift) >> 1;
        if (shift >= 0x0D) s = (s >> 25) << 11;    // faixas inválidas: 0 ou -2048
        const int p1 = v.buf[v.buf_pos + i + 11 - 0];   // amostra anterior (posição -1)
        const int p2 = v.buf[v.buf_pos + i + 10] >> 1;  // posição -2
        if (filter >= 8) {
            s += p1;
            s -= p2;
            if (filter == 8) { s += p2 >> 4; s += (p1 * -3) >> 6; }
            else { s += (p1 * -13) >> 7; s += (p2 * 3) >> 4; }
        } else if (filter) {
            s += p1 >> 1;
            s += (-p1) >> 5;
        }
        s = clamp16(s);
        s = (s16)(s * 2);
        v.buf[v.buf_pos + i] = (s16)s;
        v.buf[v.buf_pos + i + 12] = (s16)s;
    }
    v.buf_pos += 4;
    if (v.buf_pos >= 12) v.buf_pos = 0;
}

void Apu::run_envelope(int i) {
    Voice& v = v_[i];
    int env = v.env;
    if (v.env_mode == kRelease) {
        env -= 0x8;
        if (env < 0) env = 0;
        v.env = env;
        return;
    }
    const u8 adsr0 = vreg(i, 5), adsr1 = vreg(i, 6);
    int rate;
    if (adsr0 & 0x80) {
        if (v.env_mode >= kDecay) {
            env--;
            env -= env >> 8;
            rate = adsr1 & 0x1F;
            if (v.env_mode == kDecay) rate = ((adsr0 >> 3) & 0x0E) + 0x10;
        } else {
            rate = (adsr0 & 0x0F) * 2 + 1;
            env += rate < 31 ? 0x20 : 0x400;
        }
    } else {
        const u8 g = vreg(i, 7);
        const int mode = g >> 5;
        if (mode < 4) {
            env = g * 0x10;
            rate = 31;
        } else {
            rate = g & 0x1F;
            if (mode == 4) env -= 0x20;
            else if (mode < 6) { env--; env -= env >> 8; }
            else {
                env += 0x20;
                if (mode > 6 && (unsigned)v.hidden_env >= 0x600) env += 0x8 - 0x20;
            }
        }
    }
    if ((env >> 8) == (adsr1 >> 5) && v.env_mode == kDecay) v.env_mode = kSustain;
    v.hidden_env = env;
    if ((unsigned)env > 0x7FF) {
        env = env < 0 ? 0 : 0x7FF;
        if (v.env_mode == kAttack) v.env_mode = kDecay;
    }
    if (rate_tick(rate)) v.env = env;
}

void Apu::dsp_sample() {
    if (--counter_ < 0) counter_ = kCounterRange - 1;

    // KON/KOFF são lidos a cada duas amostras
    every_other_ = !every_other_;
    if (every_other_) {
        const u8 kon = kon_latch_;
        kon_latch_ = 0;
        const u8 koff = dsp_regs_[KOFF];
        for (int i = 0; i < 8; ++i) {
            Voice& v = v_[i];
            if (kon & (1 << i)) {
                v.kon_delay = 5;
                v.env_mode = kAttack;
                endx_ &= (u8)~(1 << i);
            }
            if ((koff & (1 << i)) && !v.kon_delay) v.env_mode = kRelease;
        }
    }
    const u8 flg = dsp_regs_[FLG];
    if (flg & 0x80) {   // reset suave: todas as vozes em release com envelope 0
        for (auto& v : v_) { v.env_mode = kRelease; v.env = 0; }
    }
    if (rate_tick(flg & 0x1F)) {
        const int fb = (noise_ << 13) ^ (noise_ << 14);
        noise_ = (fb & 0x4000) ^ (noise_ >> 1);
    }

    const u16 dir = (u16)(dsp_regs_[DIR] << 8);
    const u8 pmon = dsp_regs_[PMON], non = dsp_regs_[NON], eon = dsp_regs_[EON];
    int main_l = 0, main_r = 0, echo_l = 0, echo_r = 0;
    int prev_out = 0;
    for (int i = 0; i < 8; ++i) {
        Voice& v = v_[i];
        const u8 bit = (u8)(1 << i);
        int pitch = (vreg(i, 2) | (vreg(i, 3) << 8)) & 0x3FFF;
        if ((pmon & bit) && i > 0) pitch += ((prev_out >> 5) * pitch) >> 10;

        if (v.kon_delay) {
            if (v.kon_delay == 5) {
                const u16 e = (u16)(dir + vreg(i, 4) * 4);
                v.brr_addr = (u16)(ram[e] | ram[(u16)(e + 1)] << 8);
                v.brr_off = 1;
                v.buf_pos = 0;
                v.brr_header = ram[v.brr_addr];
                std::memset(v.buf, 0, sizeof(v.buf));
            }
            v.env = 0;
            v.hidden_env = 0;
            v.interp_pos = 0;
            if (--v.kon_delay & 3) v.interp_pos = 0x4000;
            pitch = 0;
        }

        // Interpolação gaussiana com as 4 amostras em volta da posição atual
        int s;
        {
            const int idx = (v.interp_pos >> 12) + v.buf_pos;
            const s16* in = &v.buf[idx];
            const s16* g = gauss_[(v.interp_pos >> 4) & 0xFF];
            s = (g[0] * in[0]) >> 11;
            s += (g[1] * in[1]) >> 11;
            s += (g[2] * in[2]) >> 11;
            s = (s16)s;
            s += (g[3] * in[3]) >> 11;
            s = clamp16(s) & ~1;
        }
        if (non & bit) s = (s16)(noise_ * 2);

        if (!v.kon_delay) run_envelope(i);
        int out = ((s * v.env) >> 11) & ~1;
        v.out = out;
        prev_out = out;

        // Fim de bloco com END e sem LOOP: a voz para
        if (!v.kon_delay && (v.brr_header & 3) == 1) { v.env_mode = kRelease; v.env = 0; }

        // Avança a posição; a cada 4 amostras decodifica mais 4 do BRR
        if (v.interp_pos >= 0x4000) {
            decode_brr(v);
            v.brr_off += 2;
            if (v.brr_off >= 9) {
                if (v.brr_header & 1) {
                    endx_ |= bit;
                    const u16 e = (u16)(dir + vreg(i, 4) * 4 + 2);
                    v.brr_addr = (u16)(ram[e] | ram[(u16)(e + 1)] << 8);
                } else {
                    v.brr_addr = (u16)(v.brr_addr + 9);
                }
                v.brr_off = 1;
                v.brr_header = ram[v.brr_addr];
            }
        }
        v.interp_pos = (v.interp_pos & 0x3FFF) + pitch;
        if (v.interp_pos > 0x7FFF) v.interp_pos = 0x7FFF;

        dsp_regs_[(i << 4) | 8] = (u8)(v.env >> 4);
        dsp_regs_[(i << 4) | 9] = (u8)(out >> 8);

        const int l = (out * (s8)vreg(i, 0)) >> 7;
        const int r = (out * (s8)vreg(i, 1)) >> 7;
        main_l = clamp16(main_l + l);
        main_r = clamp16(main_r + r);
        if (eon & bit) { echo_l = clamp16(echo_l + l); echo_r = clamp16(echo_r + r); }
    }

    // ---- eco
    const u16 esa = (u16)(dsp_regs_[ESA] << 8);
    if (echo_pos_ == 0) echo_len_ = (dsp_regs_[EDL] & 15) * 0x800;
    const u16 ea = (u16)(esa + echo_pos_);
    echo_hist_pos_ = (echo_hist_pos_ + 1) & 7;
    echo_hist_[echo_hist_pos_][0] = (s16)((s16)(ram[ea] | ram[(u16)(ea + 1)] << 8) >> 1);
    echo_hist_[echo_hist_pos_][1] = (s16)((s16)(ram[(u16)(ea + 2)] | ram[(u16)(ea + 3)] << 8) >> 1);
    int fir_l = 0, fir_r = 0;
    for (int k = 0; k < 8; ++k) {
        const int h = (echo_hist_pos_ + 1 + k) & 7;   // k = 0: amostra mais antiga
        const int c = (s8)dsp_regs_[(k << 4) | 0x0F];
        if (k < 7) {
            fir_l += (echo_hist_[h][0] * c) >> 6;
            fir_r += (echo_hist_[h][1] * c) >> 6;
            if (k == 6) { fir_l = (s16)fir_l; fir_r = (s16)fir_r; }
        } else {
            fir_l = clamp16(fir_l + ((echo_hist_[h][0] * c) >> 6)) & ~1;
            fir_r = clamp16(fir_r + ((echo_hist_[h][1] * c) >> 6)) & ~1;
        }
    }
    const int eout_l = (fir_l * (s8)dsp_regs_[EVOLL]) >> 7;
    const int eout_r = (fir_r * (s8)dsp_regs_[EVOLR]) >> 7;
    if (!(flg & 0x20)) {
        const int efb = (s8)dsp_regs_[EFB];
        const int wl = clamp16(echo_l + ((fir_l * efb) >> 7)) & ~1;
        const int wr_ = clamp16(echo_r + ((fir_r * efb) >> 7)) & ~1;
        ram[ea] = (u8)wl; ram[(u16)(ea + 1)] = (u8)(wl >> 8);
        ram[(u16)(ea + 2)] = (u8)wr_; ram[(u16)(ea + 3)] = (u8)(wr_ >> 8);
    }
    echo_pos_ += 4;
    if (echo_pos_ >= echo_len_) echo_pos_ = 0;

    int outl = clamp16(((main_l * (s8)dsp_regs_[MVOLL]) >> 7) + eout_l);
    int outr = clamp16(((main_r * (s8)dsp_regs_[MVOLR]) >> 7) + eout_r);
    if (flg & 0x40) outl = outr = 0;   // mudo
    if (sample_count < kSampleCap) {
        samples[sample_count * 2] = (s16)outl;
        samples[sample_count * 2 + 1] = (s16)outr;
        ++sample_count;
    }
}

// ---------------------------------------------------------------- save state
void Apu::serialize(std::vector<u8>& out) const {
    out.insert(out.end(), ram.begin(), ram.end());
    spc.serialize(out);
    const u8* b = &apu_begin_;
    out.insert(out.end(), b, b + ((const u8*)&apu_end_ - b));
    const u8* f = (const u8*)&frac_;
    out.insert(out.end(), f, f + sizeof(frac_));
    const u8* bu = (const u8*)&budget_;
    out.insert(out.end(), bu, bu + sizeof(budget_));
}

bool Apu::deserialize(const u8* d, size_t len, size_t& pos) {
    if (pos + ram.size() > len) return false;
    std::memcpy(ram.data(), d + pos, ram.size()); pos += ram.size();
    if (!spc.deserialize(d, len, pos)) return false;
    const size_t n = (size_t)((const u8*)&apu_end_ - &apu_begin_);
    if (pos + n + sizeof(frac_) + sizeof(budget_) > len) return false;
    std::memcpy(&apu_begin_, d + pos, n); pos += n;
    std::memcpy(&frac_, d + pos, sizeof(frac_)); pos += sizeof(frac_);
    std::memcpy(&budget_, d + pos, sizeof(budget_)); pos += sizeof(budget_);
    sample_count = 0;
    return true;
}

}  // namespace snes
