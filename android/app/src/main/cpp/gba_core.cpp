#include "gba_core.hpp"
#include "audio_engine.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>

namespace gba {

// ---- Registro de som para investigar bugs (só no PC, ligado por AMETHYST_SND_LOG=<arquivo>) ----
#if !defined(__ANDROID__)
namespace sndlog {
FILE* f = nullptr;
bool tried = false;
long frame = 0, lines = 0;
long fifoA = 0, fifoB = 0, ovf0 = 0, ovf1 = 0, dmaHit = 0, dmaMiss = 0, nzA = 0, nzB = 0, apu = 0;
long swi[256] = {};
inline bool on() {
    if (!tried) { tried = true; if (const char* p = std::getenv("AMETHYST_SND_LOG")) f = std::fopen(p, "w"); }
    return f != nullptr && frame < 7200;
}
inline void reg(const char* what, unsigned off, unsigned v) {
    if (!on() || lines > 20000) return;
    ++lines;
    std::fprintf(f, "f%ld %s %03X=%04X\n", frame, what, off, v);
}
}
#define SNDLOG(expr) do { if (sndlog::on()) { expr; } } while (0)
#else
#define SNDLOG(expr) do {} while (0)
#endif

namespace {

template <class T> inline T rd(const u8* p) { T v; std::memcpy(&v, p, sizeof v); return v; }
template <class T> inline void wr(u8* p, T v) { std::memcpy(p, &v, sizeof v); }
inline u32 ror32(u32 v, u32 n) { n &= 31; return n ? (v >> n) | (v << (32 - n)) : v; }
inline int popcnt(u32 v) { int c = 0; while (v) { v &= v - 1; ++c; } return c; }
inline u32 vram_off(u32 a) { u32 o = a & 0x1FFFF; return o >= 0x18000 ? o - 0x8000 : o; }
inline u32 rgb555(u16 c) {
    u32 r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}
// "Correção de cor LCD": mesma conta do shader de efeitos (gamma ~1.16 + mistura de canais),
// feita uma vez na tabela de cores em vez de em cada pixel na GPU.
u32 lcd_adjust(u32 abgr) {
    const float r = (float)(abgr & 0xFF) / 255.0f;
    const float g = (float)((abgr >> 8) & 0xFF) / 255.0f;
    const float b = (float)((abgr >> 16) & 0xFF) / 255.0f;
    const float lr = r * (0.84f + 0.16f * r), lg = g * (0.84f + 0.16f * g), lb = b * (0.84f + 0.16f * b);
    auto to8 = [](float v) -> u32 { v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); return (u32)(v * 255.0f + 0.5f); };
    const u32 rr = to8(0.86f * lr + 0.10f * lg + 0.04f * lb);
    const u32 gg = to8(0.05f * lr + 0.85f * lg + 0.10f * lb);
    const u32 bb = to8(0.02f * lr + 0.12f * lg + 0.86f * lb);
    return (abgr & 0xFF000000u) | (bb << 16) | (gg << 8) | rr;
}

bool read_file(const std::string& p, std::vector<u8>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
}

}  // namespace

// ============================================================================
//  BUS
// ============================================================================
void Bus::install_stub_bios() {
    // BIOS mínima: vetor de IRQ que chama o handler do jogo em [0x03007FFC],
    // e SWI/UND que simplesmente retornam (SWIs comuns são tratadas via HLE na CPU).
    bios.fill(0);
    auto put = [&](u32 a, u32 w) { wr<u32>(&bios[a], w); };
    put(0x04, 0xE1B0F00E);  // movs pc, lr
    put(0x08, 0xE1B0F00E);  // movs pc, lr
    put(0x18, 0xEA000042);  // b 0x128
    const u32 irq[] = {0xE92D500F,   // stmfd sp!, {r0-r3,r12,lr}
                       0xE3A00301,   // mov r0, #0x04000000
                       0xE28FE000,   // add lr, pc, #0
                       0xE510F004,   // ldr pc, [r0, #-4]
                       0xE8BD500F,   // ldmfd sp!, {r0-r3,r12,lr}
                       0xE25EF004};  // subs pc, lr, #4
    for (int i = 0; i < 6; ++i) put(0x128 + 4 * i, irq[i]);
}

void Bus::reset() {
    ewram.fill(0); iwram.fill(0); pal.fill(0); vram.fill(0); oam.fill(0);
    refresh_pal32();
    io.fill(0); sram.fill(0xFF);
    if (!flash.empty()) std::fill(flash.begin(), flash.end(), 0xFF);
    flash_state = 0; flash_bank = 0; flash_id = false;
    bg2_ref_x = bg2_ref_y = bg3_ref_x = bg3_ref_y = 0;
    io[0] = 0x0080; // DISPCNT após boot da BIOS (Forced Blank ativo)
    io[0x20 >> 1] = 0x0100; io[0x26 >> 1] = 0x0100;
    io[0x30 >> 1] = 0x0100; io[0x36 >> 1] = 0x0100;
    io[0x88 >> 1] = 0x0200;
    fifo_a_rd = fifo_a_wr = fifo_a_cnt = 0;
    fifo_b_rd = fifo_b_wr = fifo_b_cnt = 0;
    ds_a = ds_b = ds_prev_a = ds_prev_b = 0;
    std::memset(wave_ram, 0, sizeof(wave_ram));
    for (auto& c : psg) c = PsgCh{};
    frame_seq_acc = frame_seq_step = 0;
    keyinput = 0x3FF; halted = false;
    save_dirty = false;
    has_rtc = false;
    gpio_data_ = gpio_dir_ = gpio_ctrl_ = 0;
    rtc_ctrl_ = 0x40;
    rtc_state_ = rtc_cmd_ = rtc_bit_ = rtc_byte_idx_ = rtc_prev_clk_ = rtc_prev_cs_ = 0;
    std::memset(rtc_bytes_, 0, sizeof(rtc_bytes_));
    last_bios_op = 0xE129F000u; cpu_pc = 0x08000000u;
    io[0x300 >> 1] = 0x0001; // POSTFLG após boot da BIOS
    active_timers_mask = 0;
    for (auto& t : timers_) t = Timer{};
    for (auto& d : dma_) d = Dma{};
    if (!eeprom_.empty()) std::fill(eeprom_.begin(), eeprom_.end(), 0xFF);
    eeprom_state_ = 0; eeprom_addr_ = 0; eeprom_bits_ = 0; eeprom_shift_ = 0;
    if (!bios_loaded) install_stub_bios();
}

bool Bus::load_rom(std::vector<u8> data) {
    if (data.size() < 192 || data.size() > 0x2000000) return false;
    rom = std::move(data);
    save_kind = 0;
    // Procura byte a byte: nas ROMs originais a marca fica alinhada em 4 bytes, mas em
    // traduções e hacks recompilados (ex.: FireRed PT-BR) ela pode cair em qualquer posição.
    // Antes só olhava de 4 em 4; sem achar a marca, o FireRed ficava com SRAM no lugar do
    // Flash: "arquivo de salvamento corrompido" e "SALVANDO..." sem fim.
    auto has_tag = [&](const char* tag) -> bool {
        const size_t n = std::strlen(tag);
        return std::search(rom.begin(), rom.end(), tag, tag + n) != rom.end();
    };
    // Jogos conhecidos por código (cabeçalho 0xAC), para quando a marca foi apagada no hack.
    auto code_is = [&](const char* c3) { return rom.size() >= 0xB0 && std::memcmp(&rom[0xAC], c3, 3) == 0; };
    const bool pokemon_flash = code_is("BPR") || code_is("BPG") || code_is("BPE") || code_is("AXV") || code_is("AXP");
    if (has_tag("FLASH1M_V") || pokemon_flash) { save_kind = 2; flash.assign(128 * 1024, 0xFF); }
    else if (has_tag("FLASH512_V") || has_tag("FLASH_V")) { save_kind = 1; flash.assign(64 * 1024, 0xFF); }
    else flash.clear();
    // Um chip só: se o jogo usa Flash, uma palavra "EEPROM_V" solta no hack não vale.
    has_eeprom_ = save_kind == 0 && has_tag("EEPROM_V");
    // O jogo diz qual chip de save usa (biblioteca da Nintendo gravada na ROM).
    save_detected_ = save_kind != 0 || has_eeprom_ || has_tag("SRAM_V") || has_tag("SRAM_F_V");
    rom_eeprom_ = has_eeprom_; rom_save_kind_ = save_kind;
    if (has_eeprom_) { eeprom_.assign(8192, 0xFF); eeprom_is_14bit_ = false; }
    else eeprom_.clear();
    return true;
}

bool Bus::load_bios(const std::vector<u8>& data) {
    if (data.size() != 0x4000) return false;
    std::memcpy(bios.data(), data.data(), 0x4000);
    bios_loaded = true;
    return true;
}

const u8* Bus::save_data() const {
    if (has_eeprom_ && !eeprom_.empty()) return eeprom_.data();
    if (save_kind != 0 && !flash.empty()) return flash.data();
    return sram.data();
}

size_t Bus::save_size() const {
    if (has_eeprom_ && !eeprom_.empty()) return eeprom_.size();
    if (save_kind != 0 && !flash.empty()) return flash.size();
    return 0x8000u; // 32KB SRAM padrão GBA
}

void Bus::apply_save_override(int kind) {
    // A opção "Tipo de Save GBA" vale para todos os jogos GBA. Se ela forçasse, por exemplo,
    // SRAM num jogo com EEPROM (Zelda Minish Cap), o jogo lia lixo ("arquivo corrompido") e
    // não conseguia salvar. Quando a própria ROM diz o tipo, a detecção automática vence;
    // a opção só serve para jogos sem essa marca.
    if (save_detected_) return;
    if (kind == 1) { // SRAM
        save_kind = 0; has_eeprom_ = false; flash.clear(); eeprom_.clear();
    } else if (kind == 2) { // Flash 64K
        save_kind = 1; has_eeprom_ = false; eeprom_.clear(); flash.assign(64 * 1024, 0xFF);
    } else if (kind == 3) { // Flash 128K
        save_kind = 2; has_eeprom_ = false; eeprom_.clear(); flash.assign(128 * 1024, 0xFF);
    } else if (kind == 4) { // EEPROM
        save_kind = 0; has_eeprom_ = true; flash.clear(); eeprom_.assign(8192, 0xFF);
    }
}

void Bus::load_save_data(const u8* data, size_t len) {
    if (!data || !len) return;
    if (has_eeprom_ && !eeprom_.empty()) {
        // Um .sav maior que 8 KB veio de outro tipo de chip (ex.: gravado quando a opção
        // forçava SRAM). Copiar ele para a EEPROM só faria o jogo ver "arquivo corrompido".
        if (len > eeprom_.size()) return;
        std::memcpy(eeprom_.data(), data, std::min(len, eeprom_.size()));
    } else if (save_kind != 0 && !flash.empty()) {
        std::memcpy(flash.data(), data, std::min(len, flash.size()));
    } else {
        std::memcpy(sram.data(), data, std::min(len, sram.size()));
    }
    save_dirty = false;
}

void Bus::rtc_latch_time() {
    auto bcd = [](int v) -> u8 { return (u8)(((v / 10) << 4) | (v % 10)); };
    std::time_t now = std::time(nullptr);
    std::tm* tm_p = std::localtime(&now);
    if (!tm_p) return;
    int yr = tm_p->tm_year >= 100 ? (tm_p->tm_year - 100) : 0;
    rtc_bytes_[0] = bcd(yr % 100);
    rtc_bytes_[1] = bcd(tm_p->tm_mon + 1);
    rtc_bytes_[2] = bcd(tm_p->tm_mday);
    rtc_bytes_[3] = bcd(tm_p->tm_wday);
    int hr = tm_p->tm_hour;
    if (rtc_ctrl_ & 0x40) {
        rtc_bytes_[4] = bcd(hr);
    } else {
        u8 pm = (hr >= 12) ? 0x80u : 0u;
        int h12 = hr % 12;
        if (h12 == 0) h12 = 12;
        rtc_bytes_[4] = (u8)(bcd(h12) | pm);
    }
    rtc_bytes_[5] = bcd(tm_p->tm_min);
    rtc_bytes_[6] = bcd(tm_p->tm_sec);
}

u16 Bus::rtc_read_gpio(u32 a) const {
    if (a == 0x080000C4u) {
        u8 d = gpio_data_ & 0xFu;
        if (rtc_state_ == 2 && !(gpio_dir_ & 2u) && rtc_byte_idx_ < 7) {
            u8 bitval = (rtc_bytes_[rtc_byte_idx_] >> rtc_bit_) & 1u;
            d = (u8)((d & ~2u) | (bitval << 1));
        }
        return d;
    }
    if (a == 0x080000C6u) return gpio_dir_ & 0xFu;
    if (a == 0x080000C8u) return gpio_ctrl_ & 1u;
    return 0;
}

void Bus::rtc_write_gpio(u32 a, u16 v) {
    has_rtc = true;
    if (a == 0x080000C6u) { gpio_dir_ = (u8)(v & 0xF); return; }
    if (a == 0x080000C8u) { gpio_ctrl_ = (u8)(v & 1); return; }
    if (a != 0x080000C4u) return;

    const u8 out = (u8)(v & 0xF);
    gpio_data_ = (u8)((gpio_data_ & ~gpio_dir_) | (out & gpio_dir_));
    const u8 clk = out & 1u;
    const u8 sio = (out >> 1) & 1u;
    const u8 cs  = (out >> 2) & 1u;

    auto cmd_len = [](u8 reg) -> int {
        switch (reg) {
            case 1: return 1; // Control
            case 2: return 7; // DateTime
            case 3: return 3; // Time
            default: return 0;
        }
    };

    if (!cs) {
        rtc_state_ = 0; rtc_bit_ = 0; rtc_byte_idx_ = 0;
    } else if (!rtc_prev_cs_ && cs) {
        rtc_state_ = 0; rtc_bit_ = 0; rtc_byte_idx_ = 0; rtc_cmd_ = 0;
    } else if (!rtc_prev_clk_ && clk) {
        // Rising edge SCK
        if (rtc_state_ == 0) {
            rtc_cmd_ = (u8)((rtc_cmd_ << 1) | sio);
            if (++rtc_bit_ == 8) {
                rtc_bit_ = 0; rtc_byte_idx_ = 0;
                if ((rtc_cmd_ & 0xF0u) == 0x60u) {
                    const u8 reg = (rtc_cmd_ >> 1) & 7u;
                    const bool is_read = (rtc_cmd_ & 1u) != 0;
                    if (reg == 0) {
                        rtc_ctrl_ = 0x40;
                        rtc_state_ = 0;
                    } else if (is_read) {
                        if (reg == 1) rtc_bytes_[0] = rtc_ctrl_;
                        else if (reg == 2) rtc_latch_time();
                        else if (reg == 3) { rtc_latch_time(); rtc_bytes_[0] = rtc_bytes_[4]; rtc_bytes_[1] = rtc_bytes_[5]; rtc_bytes_[2] = rtc_bytes_[6]; }
                        rtc_state_ = cmd_len(reg) > 0 ? 2 : 0;
                        if (rtc_state_ == 2 && !(gpio_dir_ & 2u)) {
                            gpio_data_ = (u8)((gpio_data_ & ~2u) | ((rtc_bytes_[0] & 1u) << 1));
                        }
                    } else {
                        rtc_state_ = cmd_len(reg) > 0 ? 1 : 0;
                    }
                }
            }
        } else if (rtc_state_ == 1) {
            const u8 reg = (rtc_cmd_ >> 1) & 7u;
            const int len = cmd_len(reg);
            if (rtc_byte_idx_ < len) {
                rtc_bytes_[rtc_byte_idx_] = (u8)((rtc_bytes_[rtc_byte_idx_] >> 1) | (sio << 7));
                if (++rtc_bit_ == 8) {
                    rtc_bit_ = 0;
                    if (++rtc_byte_idx_ >= len) {
                        if (reg == 1) rtc_ctrl_ = rtc_bytes_[0] & 0x7Fu;
                        rtc_state_ = 0;
                    }
                }
            }
        }
    } else if (rtc_prev_clk_ && !clk && rtc_state_ == 2) {
        // Falling edge SCK: shift next bit onto SIO
        const u8 reg = (rtc_cmd_ >> 1) & 7u;
        const int len = cmd_len(reg);
        if (++rtc_bit_ == 8) {
            rtc_bit_ = 0;
            ++rtc_byte_idx_;
        }
        if (rtc_byte_idx_ < len) {
            if (!(gpio_dir_ & 2u)) {
                u8 bitval = (rtc_bytes_[rtc_byte_idx_] >> rtc_bit_) & 1u;
                gpio_data_ = (u8)((gpio_data_ & ~2u) | (bitval << 1));
            }
        } else {
            rtc_state_ = 0;
        }
    }
    rtc_prev_clk_ = clk;
    rtc_prev_cs_ = cs;
}

template <class T> T Bus::read_slow(u32 a) {
    const u32 region = a >> 24;
    if constexpr (sizeof(T) > 1) a &= ~(u32)(sizeof(T) - 1);
    if (region >= 0x8 && region <= 0xD) {
        if (has_rtc && (gpio_ctrl_ & 1) && a >= 0x080000C4u && a <= 0x080000C9u) {
            return (T)rtc_read_gpio(a);
        }
        if (region == 0xD && has_eeprom_ && (rom.size() <= 0x1000000u || a >= 0x0DFFFF00u)) {
            if (eeprom_state_ == 3) {
                u16 bit = 0;
                if (eeprom_bits_ >= 4 && eeprom_bits_ < 68) {
                    int di = eeprom_bits_ - 4;
                    u32 byteOff = ((u32)eeprom_addr_ * 8u + (u32)(di >> 3)) & 0x1FFFu;
                    bit = (eeprom_[byteOff] >> (7 - (di & 7))) & 1u;
                }
                if (++eeprom_bits_ >= 68) { eeprom_state_ = 0; eeprom_bits_ = 0; }
                return (T)bit;
            }
            return (T)1;
        }
        u32 o = a & 0x1FFFFFF;
        if (o + sizeof(T) <= rom.size()) return rd<T>(&rom[o]);
        u32 v = ((a >> 1) & 0xFFFF) | ((((a + 2) >> 1) & 0xFFFF) << 16);  // open bus da ROM
        return (T)v;
    }
    switch (region) {
        case 0x0: {
            if (a >= 0x4000) return (T)(open_bus() >> ((a & 3u) * 8u));
            if (cpu_pc >= 0x4000) return (T)(last_bios_op >> ((a & 3u) * 8u));
            return rd<T>(&bios[a]);
        }
        case 0x2: return rd<T>(&ewram[a & 0x3FFFF]);
        case 0x3: return rd<T>(&iwram[a & 0x7FFF]);
        case 0x4: return io_read<T>(a);
        case 0x5: return rd<T>(&pal[a & 0x3FF]);
        case 0x6: return rd<T>(&vram[vram_off(a)]);
        case 0x7: return rd<T>(&oam[a & 0x3FF]);
        case 0xE: case 0xF: {
            u32 off = a & 0xFFFF;
            u8 b = 0xFF;
            if (save_kind != 0 && !flash.empty()) {
                if (flash_id && off < 2) {
                    b = (save_kind == 2) ? (off == 0 ? 0x62 : 0x13) : (off == 0 ? 0x32 : 0x1B);
                } else {
                    u32 full = ((u32)flash_bank << 16) | off;
                    b = full < flash.size() ? flash[full] : 0xFF;
                }
            } else {
                b = sram[off & 0x7FFFu];
            }
            return (T)((u32)b * ((u32)(T)~T(0) / 255u));
        }
        default: return (T)(open_bus() >> ((a & 3u) * 8u));  // região sem nada (0x01, >= 0x10)
    }
}

// Ler um endereço sem nada mapeado devolve o que ficou no barramento: a instrução que a CPU
// está buscando (2 adiante em Thumb, 2 adiante em ARM). Antes devolvia 0, e o Zelda Minish Cap
// lê uma tabela de animação "fantasma" na abertura: com zeros o laço que soma as durações
// nunca termina e a tela fica preta depois dos vitrais.
u32 Bus::open_bus() const {
    const u32 pc = cpu_pc;
    const u32 rg = pc >> 24;
    const bool code_ok = (rg == 0x2 || rg == 0x3 || (rg >= 0x8 && rg <= 0xD));
    if (!code_ok) return pc < 0x4000 ? last_bios_op : 0;
    auto rd16 = [&](u32 x) -> u32 {
        x &= ~1u;
        const u32 r = x >> 24;
        if (r == 0x2) return rd<u16>(&ewram[x & 0x3FFFE]);
        if (r == 0x3) return rd<u16>(&iwram[x & 0x7FFE]);
        u32 o = x & 0x1FFFFFE;
        return o + 2 <= rom.size() ? rd<u16>(&rom[o]) : ((x >> 1) & 0xFFFF);
    };
    if (cpu_thumb) { u32 op = rd16(pc + 4); return op | (op << 16); }
    return rd16(pc + 8) | (rd16(pc + 10) << 16);
}

template <class T> void Bus::write_slow(u32 a, T v) {
    const u32 orig_a = a;
    const u32 region = a >> 24;
    if constexpr (sizeof(T) > 1) a &= ~(u32)(sizeof(T) - 1);
    switch (region) {
        case 0x2: wr<T>(&ewram[a & 0x3FFFF], v); break;
        case 0x3: wr<T>(&iwram[a & 0x7FFF], v); break;
        case 0x4: io_write<T>(a, v); break;
        case 0x5: {
            if constexpr (sizeof(T) == 1) wr<u16>(&pal[a & 0x3FE], (u16)((u32)v * 0x0101));
            else wr<T>(&pal[a & 0x3FF], v);
            if (color_lut) {
                const u32 i = (a & 0x3FF) >> 1;
                pal32[i] = color_lut[rd_pal(i) & 0x7FFFu];
                if constexpr (sizeof(T) == 4) pal32[i + 1] = color_lut[rd_pal(i + 1) & 0x7FFFu];
            }
            break;
        }
        case 0x6: {
            u32 o = vram_off(a);
            if constexpr (sizeof(T) == 1) {
                if (o < (((io[0] & 7) >= 3) ? 0x14000u : 0x10000u))
                    wr<u16>(&vram[o & ~1u], (u16)((u32)v * 0x0101));
            } else wr<T>(&vram[o], v);
            break;
        }
        case 0x7:
            if constexpr (sizeof(T) > 1) wr<T>(&oam[a & 0x3FF], v);
            break;
        case 0x8:
            if (a >= 0x080000C4u && a <= 0x080000C8u) rtc_write_gpio(a, (u16)v);
            break;
        case 0xD: {
            if (has_eeprom_ && (rom.size() <= 0x1000000u || a >= 0x0DFFFF00u)) {
                u8 bit = (u8)(v & 1);
                if (eeprom_state_ == 0) {
                    if (bit == 1) { eeprom_state_ = 1; eeprom_bits_ = 0; eeprom_shift_ = 0; }
                } else if (eeprom_state_ == 1) {
                    eeprom_state_ = (bit == 1) ? 2 : 4; // 2=read, 4=write
                    eeprom_bits_ = 0; eeprom_shift_ = 0;
                } else if (eeprom_state_ == 2) { // read addr + stop
                    int addrBits = eeprom_is_14bit_ ? 14 : 6;
                    if (eeprom_bits_ < addrBits) {
                        eeprom_shift_ = (eeprom_shift_ << 1) | bit;
                        ++eeprom_bits_;
                    } else {
                        eeprom_addr_ = (u16)(eeprom_shift_ & 0x3FFu);
                        eeprom_state_ = 3;
                        eeprom_bits_ = 0;
                    }
                } else if (eeprom_state_ == 4) { // write addr (6/14) + 64 data + stop
                    int addrBits = eeprom_is_14bit_ ? 14 : 6;
                    if (eeprom_bits_ < addrBits) {
                        eeprom_shift_ = (eeprom_shift_ << 1) | bit;
                        ++eeprom_bits_;
                        if (eeprom_bits_ == addrBits) {
                            eeprom_addr_ = (u16)(eeprom_shift_ & 0x3FFu);
                            eeprom_shift_ = 0;
                        }
                    } else if (eeprom_bits_ < addrBits + 64) {
                        eeprom_shift_ = (eeprom_shift_ << 1) | bit;
                        ++eeprom_bits_;
                        if (eeprom_bits_ == addrBits + 64) {
                            u32 base = ((u32)eeprom_addr_ * 8u) & 0x1FF8u;
                            for (int b = 0; b < 8; ++b)
                                eeprom_[base + b] = (u8)((eeprom_shift_ >> ((7 - b) * 8)) & 0xFFu);
                            save_dirty = true;
                        }
                    } else {
                        eeprom_state_ = 0;
                        eeprom_bits_ = 0;
                    }
                }
            }
            break;
        }
        case 0xE: case 0xF: {
            u32 off = orig_a & 0xFFFF;
            u8 b = (u8)((u32)v >> ((orig_a & (sizeof(T) - 1)) * 8));
            if (save_kind != 0 && !flash.empty()) {
                if (flash_state == 0xA0) {
                    u32 full = ((u32)flash_bank << 16) | off;
                    if (full < flash.size()) { flash[full] &= b; save_dirty = true; }
                    flash_state = 0;
                } else if (flash_state == 0xB0 && off == 0) {
                    flash_bank = b & 1; flash_state = 0;
                } else if (flash_state == 5) {
                    // Apagar: 0x10 em 0x5555 = chip inteiro; 0x30 no endereço do setor = só esse setor de 4 KB.
                    if (off == 0x5555 && b == 0x10) { std::fill(flash.begin(), flash.end(), 0xFF); save_dirty = true; }
                    else if (b == 0x30) {
                        u32 sec = ((u32)flash_bank << 16) | (off & 0xF000u);
                        if (sec + 0x1000u <= flash.size()) {
                            std::fill(flash.begin() + sec, flash.begin() + sec + 0x1000u, 0xFF);
                            save_dirty = true;
                        }
                    }
                    flash_state = 0;
                // Estes dois passos de "apagar" (AA e 55 depois do 0x80) precisam ser checados ANTES da
                // regra geral "AA em 0x5555 começa um comando". Antes a regra geral engolia o AA, o apagar
                // nunca chegava ao fim e o segundo save em diante não gravava nada: o FireRed ficava para
                // sempre em "SALVANDO...".
                } else if (flash_state == 3 && off == 0x5555 && b == 0xAA) flash_state = 4;
                else if (flash_state == 4 && off == 0x2AAA && b == 0x55) flash_state = 5;
                else if (b == 0xF0 && flash_state == 0) {
                    flash_id = false;
                } else if (off == 0x5555 && b == 0xAA) flash_state = 1;
                else if (off == 0x2AAA && b == 0x55 && flash_state == 1) flash_state = 2;
                else if (flash_state == 2 && off == 0x5555) {
                    if (b == 0x90) { flash_id = true; flash_state = 0; }
                    else if (b == 0xF0) { flash_id = false; flash_state = 0; }
                    else if (b == 0x80) flash_state = 3;
                    else if (b == 0xA0) flash_state = 0xA0;
                    else if (b == 0xB0) flash_state = 0xB0;
                    else flash_state = 0;
                } else flash_state = 0;
            } else {
                sram[off & 0x7FFFu] = b;
                save_dirty = true;
            }
            break;
        }
        default: break;
    }
}

template <class T> T Bus::io_read(u32 a) {
    u32 off = a & 0x3FF;
    if constexpr (sizeof(T) == 4) return (T)(io_read16(off) | ((u32)io_read16(off + 2) << 16));
    else if constexpr (sizeof(T) == 2) return (T)io_read16(off);
    else return (T)(io_read16(off & ~1u) >> ((off & 1) * 8));
}

template <class T> void Bus::io_write(u32 a, T v) {
    u32 off = a & 0x3FF;
    if constexpr (sizeof(T) == 4) {
        if (off == 0x0A0) { push_fifo(0, (u32)v); return; }
        if (off == 0x0A4) { push_fifo(1, (u32)v); return; }
        io_write16(off, (u16)v); io_write16(off + 2, (u16)(v >> 16));
    }
    else if constexpr (sizeof(T) == 2) io_write16(off, (u16)v);
    else {
        if (off == 0x301) { halted = true; return; }       // HALTCNT
        if (off >= 0x0A0 && off < 0x0A4) { push_fifo8(0, (u8)v); return; }
        if (off >= 0x0A4 && off < 0x0A8) { push_fifo8(1, (u8)v); return; }
        u32 base = off & ~1u;
        u16 cur = (base == kIF) ? 0 : io[base >> 1];       // IF: só o byte escrito confirma
        cur = (off & 1) ? (u16)((cur & 0x00FF) | ((u32)v << 8)) : (u16)((cur & 0xFF00) | v);
        if (base >= 0x60 && base < 0x80) {
            io[base >> 1] = cur;
            bool can_trig = (off & 1) != 0;
            psg_write(base, cur, can_trig);
            return;
        }
        io_write16(base, cur);
    }
}

u16 Bus::io_read16(u32 off) {
    off &= 0x3FE;
    if (off == kKEYINPUT) return keyinput;
    if (off == 0x84) {
        return (u16)((io[0x84 >> 1] & 0x80u)
            | (psg[0].on ? 1u : 0u) | (psg[1].on ? 2u : 0u)
            | (psg[2].on ? 4u : 0u) | (psg[3].on ? 8u : 0u));
    }
    if (off >= 0x90 && off < 0xA0) {
        u32 base = (off - 0x90) + ((io[0x70 >> 1] & 0x40) ? 0 : 16);
        return (u16)(wave_ram[base] | ((u16)wave_ram[base + 1] << 8));
    }
    if (off >= 0x100 && off < 0x110 && !(off & 2)) return timers_[(off - 0x100) >> 2].counter;
    return io[off >> 1];
}

void Bus::io_write16(u32 off, u16 v) {
    off &= 0x3FE;
    const u32 idx = off >> 1;
    SNDLOG(if ((off >= 0x80 && off <= 0x8A) || (off >= 0xBA && off < 0xE0 && ((off - 0xB0) % 12 == 10 || (off - 0xB0) % 12 == 4 || (off - 0xB0) % 12 == 6)) ||
               (off >= 0x100 && off < 0x110) || off == kIE || off == kIME)
               sndlog::reg("w", off, v));
    if (off == kDISPSTAT) {
        u16 nv = (u16)((io[idx] & 7) | (v & 0xFFF8));
        if ((nv >> 8) == io[kVCOUNT >> 1]) {
            // Só gera a IRQ de VCount se a linha passou a coincidir agora (o jogo trocou o LYC para a linha
            // atual). Reescrever o DISPSTAT na linha que já coincidia não pode gerar outra IRQ: o Zelda Minish
            // Cap faz isso dentro do próprio tratador de VCount, que rodava duas vezes por quadro, chamando o
            // som (m4aSoundMain) 2x: música no dobro da velocidade e estalos a cada ~100 ms.
            const bool wasMatch = (io[idx] & 4) != 0;
            nv |= 4;
            if ((nv & 0x20) && !wasMatch) request_irq(Irq::VCount);
        } else {
            nv &= (u16)~4;
        }
        io[idx] = nv;
        return;
    }
    if (off == kVCOUNT || off == kKEYINPUT) return;
    if (off == kIF) { io[idx] &= (u16)~v; return; }
    if (off == kIME) { io[idx] = v & 1; return; }
    if (off == 0xA0 || off == 0xA2) { push_fifo16(0, v); return; }
    if (off == 0xA4 || off == 0xA6) { push_fifo16(1, v); return; }
    if (off == 0x82) {                                       // SOUNDCNT_H + FIFO reset
        if (v & 0x0800) { fifo_a_rd = fifo_a_wr = fifo_a_cnt = 0; ds_a = ds_prev_a = 0; }
        if (v & 0x8000) { fifo_b_rd = fifo_b_wr = fifo_b_cnt = 0; ds_b = ds_prev_b = 0; }
        io[idx] = v & 0x770Fu;
        return;
    }
    if (off == 0x84) {                                       // SOUNDCNT_X (Master Sound)
        if (!(v & 0x80)) {
            for (auto& c : psg) c.on = false;
            fifo_a_rd = fifo_a_wr = fifo_a_cnt = 0;
            fifo_b_rd = fifo_b_wr = fifo_b_cnt = 0;
            ds_a = ds_b = ds_prev_a = ds_prev_b = 0;
        }
        io[idx] = (io[idx] & 0x0F) | (v & 0x80);
        return;
    }
    if (off == 0x88) { io[idx] = v & 0xC3FEu; return; }      // SOUNDBIAS
    if (off >= 0x60 && off < 0x80) { io[idx] = v; psg_write(off, v); return; }
    if (off >= 0x90 && off < 0xA0) {
        u32 base = (off - 0x90) + ((io[0x70 >> 1] & 0x40) ? 0 : 16);
        wave_ram[base] = (u8)(v & 0xFF);
        wave_ram[base + 1] = (u8)(v >> 8);
        io[idx] = v;
        return;
    }
    if (off >= 0x28 && off < 0x30) {
        io[idx] = v;
        u32 raw = io[0x28 >> 1] | ((u32)io[0x2A >> 1] << 16);
        if (off < 0x2C) bg2_ref_x = ((s32)(raw << 4)) >> 4;
        else { raw = io[0x2C >> 1] | ((u32)io[0x2E >> 1] << 16); bg2_ref_y = ((s32)(raw << 4)) >> 4; }
        return;
    }
    if (off >= 0x38 && off < 0x40) {
        io[idx] = v;
        u32 raw = io[0x38 >> 1] | ((u32)io[0x3A >> 1] << 16);
        if (off < 0x3C) bg3_ref_x = ((s32)(raw << 4)) >> 4;
        else { raw = io[0x3C >> 1] | ((u32)io[0x3E >> 1] << 16); bg3_ref_y = ((s32)(raw << 4)) >> 4; }
        return;
    }
    if (off >= 0x100 && off < 0x110) {                      // timers
        int i = (off - 0x100) >> 2;
        if (off & 2) {
            bool was = io[idx] & 0x80;
            io[idx] = v;
            if (!was && (v & 0x80)) { timers_[i].counter = io[(0x100 >> 1) + 2 * i]; timers_[i].acc = 0; }
            if ((v & 0x80) && !(i > 0 && (v & 4))) active_timers_mask |= (u8)(1u << i);
            else active_timers_mask &= (u8)~(1u << i);
        } else io[idx] = v;
        return;
    }
    if (off >= 0xB0 && off < 0xE0) {                        // DMA
        bool was = io[idx] & 0x8000;
        io[idx] = v;
        int i = (off - 0xB0) / 12;
        int reg = (off - 0xB0) % 12;
        if (reg < 4) dma_[i].dirty_src = true;
        if (reg == 10) {
            if ((!was || dma_[i].dirty_src) && (v & 0x8000)) {
                latch_dma_src_dst(i); latch_dma_count(i);
                dma_[i].dirty_src = false;
                if (((v >> 12) & 3) == 0) run_dma(i);       // imediato
            }
        }
        return;
    }
    io[idx] = v;
}

u8  Bus::read_slow8(u32 a)  { return read_slow<u8>(a); }
u16 Bus::read_slow16(u32 a) { return read_slow<u16>(a); }
u32 Bus::read_slow32(u32 a) { return read_slow<u32>(a); }
void Bus::write_slow8(u32 a, u8 v)   { write_slow<u8>(a, v); }
void Bus::write_slow16(u32 a, u16 v) { write_slow<u16>(a, v); }
void Bus::write_slow32(u32 a, u32 v) { write_slow<u32>(a, v); }

void Bus::psg_write(u32 off, u16 v, bool can_trigger) {
    if (off == 0x62) {
        psg[0].len = 64 - (v & 63); psg[0].env_vol = (v >> 12) & 15; psg[0].env_up = (v & 0x0800) != 0; psg[0].env_period = (v >> 8) & 7;
        if ((v & 0xF800) == 0) psg[0].on = false;
    }
    else if (off == 0x64) {
        if (can_trigger && (v & 0x8000)) {
            bool dac = (io[0x62 >> 1] & 0xF800) != 0 && (io[0x84 >> 1] & 0x80) != 0;
            psg[0].on = dac; if (!psg[0].len) psg[0].len = 64;
            psg[0].env_vol = (io[0x62 >> 1] >> 12) & 15; psg[0].env_cnt = psg[0].env_period;
            psg[0].sweep_shadow = v & 0x7FFu;
            u16 sw = io[0x60 >> 1];
            int sp = (sw >> 4) & 7, sh = sw & 7;
            psg[0].sweep_cnt = (u8)(sp ? sp : 8);
            psg[0].sweep_on = (sp != 0 || sh != 0);
            if (sh != 0) {
                int delta = (int)(psg[0].sweep_shadow >> sh);
                int nf = (sw & 8) ? ((int)psg[0].sweep_shadow - delta) : ((int)psg[0].sweep_shadow + delta);
                if (nf > 2047) psg[0].on = false;
            }
        }
        io[0x64 >> 1] &= 0x7FFFu;
    }
    else if (off == 0x68) {
        psg[1].len = 64 - (v & 63); psg[1].env_vol = (v >> 12) & 15; psg[1].env_up = (v & 0x0800) != 0; psg[1].env_period = (v >> 8) & 7;
        if ((v & 0xF800) == 0) psg[1].on = false;
    }
    else if (off == 0x6C) {
        if (can_trigger && (v & 0x8000)) {
            bool dac = (io[0x68 >> 1] & 0xF800) != 0 && (io[0x84 >> 1] & 0x80) != 0;
            psg[1].on = dac; if (!psg[1].len) psg[1].len = 64;
            psg[1].env_vol = (io[0x68 >> 1] >> 12) & 15; psg[1].env_cnt = psg[1].env_period;
        }
        io[0x6C >> 1] &= 0x7FFFu;
    }
    else if (off == 0x70 && !(v & 0x80)) { psg[2].on = false; }
    else if (off == 0x72) { psg[2].len = 256 - (v & 255); }
    else if (off == 0x74) {
        if (can_trigger && (v & 0x8000)) {
            psg[2].on = ((io[0x70 >> 1] & 0x80) != 0) && ((io[0x84 >> 1] & 0x80) != 0);
            if (!psg[2].len) psg[2].len = 256;
            psg[2].phase = 0.0f;
        }
        io[0x74 >> 1] &= 0x7FFFu;
    }
    else if (off == 0x78) {
        psg[3].len = 64 - (v & 63); psg[3].env_vol = (v >> 12) & 15; psg[3].env_up = (v & 0x0800) != 0; psg[3].env_period = (v >> 8) & 7;
        if ((v & 0xF800) == 0) psg[3].on = false;
    }
    else if (off == 0x7C) {
        if (can_trigger && (v & 0x8000)) {
            bool dac = (io[0x78 >> 1] & 0xF800) != 0 && (io[0x84 >> 1] & 0x80) != 0;
            psg[3].on = dac; if (!psg[3].len) psg[3].len = 64;
            psg[3].env_vol = (io[0x78 >> 1] >> 12) & 15; psg[3].env_cnt = psg[3].env_period;
            psg[3].lfsr = 0x7FFF;
        }
        io[0x7C >> 1] &= 0x7FFFu;
    }
}

void Bus::step_apu_32768(float& outL, float& outR) {
    // Valor médio de cada canal DirectSound durante a janela de 512 ciclos (ver ds_sum_* em gba_core.hpp).
    float avgA = (float)ds_a, avgB = (float)ds_b;
    if (ds_sum_cyc > 0) {
        const float inv = 1.0f / (float)ds_sum_cyc;
        avgA = ds_sum_a * inv;
        avgB = ds_sum_b * inv;
    }
    ds_sum_a = ds_sum_b = 0.0f;
    ds_sum_cyc = 0;

    if (!(io[0x84 >> 1] & 0x80)) {
        outL = outR = 0.0f;
        return;
    }

    // Sequenciador de frames a 512 Hz: 32768 Hz / 64 = 512 Hz exatos
    if (++frame_seq_acc >= 64) {
        frame_seq_acc -= 64;
        if ((frame_seq_step & 1) == 0) {
            for (int c = 0; c < 4; ++c) {
                u16 ctrl = io[(c == 0 ? 0x64 : c == 1 ? 0x6C : c == 2 ? 0x74 : 0x7C) >> 1];
                if (psg[c].on && (ctrl & 0x4000) && psg[c].len > 0 && --psg[c].len == 0) psg[c].on = false;
            }
        }
        if ((frame_seq_step == 2 || frame_seq_step == 6) && psg[0].on && psg[0].sweep_on) {
            if (--psg[0].sweep_cnt == 0) {
                u16 sw = io[0x60 >> 1];
                int sp = (sw >> 4) & 7, sh = sw & 7;
                psg[0].sweep_cnt = (u8)(sp ? sp : 8);
                if (sp != 0) {
                    int delta = (int)(psg[0].sweep_shadow >> sh);
                    int nf = (sw & 8) ? ((int)psg[0].sweep_shadow - delta) : ((int)psg[0].sweep_shadow + delta);
                    if (nf > 2047) {
                        psg[0].on = false;
                    } else if (sh != 0 && nf >= 0) {
                        psg[0].sweep_shadow = (u16)nf;
                        io[0x64 >> 1] = (u16)((io[0x64 >> 1] & ~0x7FFu) | (u16)nf);
                        int nf2 = (sw & 8) ? (nf - (nf >> sh)) : (nf + (nf >> sh));
                        if (nf2 > 2047) psg[0].on = false;
                    }
                }
            }
        }
        if (frame_seq_step == 7) {
            for (int c : {0, 1, 3}) {
                if (psg[c].on && psg[c].env_period > 0 && --psg[c].env_cnt <= 0) {
                    psg[c].env_cnt = psg[c].env_period;
                    if (psg[c].env_up && psg[c].env_vol < 15) ++psg[c].env_vol;
                    else if (!psg[c].env_up && psg[c].env_vol > 0) --psg[c].env_vol;
                }
            }
        }
        frame_seq_step = (frame_seq_step + 1) & 7;
    }

    static constexpr float kDuty[4] = {0.125f, 0.25f, 0.5f, 0.75f};
    static constexpr float kInv32768 = 1.0f / 32768.0f;
    float chS[4]{};

    for (int c = 0; c < 2; ++c) {
        if (!psg[c].on || psg[c].env_vol == 0) continue;
        u16 fraw = io[(c == 0 ? 0x64 : 0x6C) >> 1] & 0x7FF;
        if (fraw >= 2040) continue;
        float freq = 131072.0f / (float)(2048 - (int)fraw);
        const float inc = freq * kInv32768;
        const float p0 = psg[c].phase;
        psg[c].phase += inc;
        if (psg[c].phase >= 1.0f) psg[c].phase -= (int)psg[c].phase;
        const float d = kDuty[(io[(c == 0 ? 0x62 : 0x68) >> 1] >> 6) & 3];
        // Média exata da quadrada no trecho da amostra (não só o valor no instante): as bordas deixam de
        // "pular" de amostra em amostra, o que gerava notas fantasmas (aliasing) só ~15 dB abaixo do tom.
        auto high = [d](float p) -> float { return (p >= 1.0f) ? d + std::min(p - 1.0f, d) : std::min(p, d); };
        const float s = 2.0f * (high(p0 + inc) - high(p0)) / inc - 1.0f;
        chS[c] = s * ((float)psg[c].env_vol / 15.0f);
    }

    if (psg[2].on && (io[0x70 >> 1] & 0x80)) {
        u16 s3l = io[0x70 >> 1];
        u16 fraw = io[0x74 >> 1] & 0x7FF;
        float freq = 2097152.0f / (float)(2048 - (int)fraw);
        bool dim64 = (s3l & 0x20) != 0;
        float wrapLen = dim64 ? 64.0f : 32.0f;
        psg[2].phase += freq * kInv32768;
        if (psg[2].phase >= wrapLen) psg[2].phase -= wrapLen * (int)(psg[2].phase / wrapLen);
        int idx = (int)psg[2].phase & (dim64 ? 63 : 31);
        int bank = dim64 ? ((idx >= 32) ? 16 : 0) : ((s3l & 0x40) ? 16 : 0);
        int bidx = idx & 31;
        u8 b = wave_ram[bank + (bidx >> 1)];
        int nib = (bidx & 1) ? (b & 15) : (b >> 4);
        u16 s3h = io[0x72 >> 1];
        float sc = (s3h & 0x8000) ? 0.75f
            : (((s3h >> 13) & 3) == 1) ? 1.0f
            : (((s3h >> 13) & 3) == 2) ? 0.5f
            : (((s3h >> 13) & 3) == 3) ? 0.25f : 0.0f;
        chS[2] = ((nib / 7.5f) - 1.0f) * sc;
    }

    if (psg[3].on && psg[3].env_vol > 0) {
        u16 nreg = io[0x7C >> 1];
        u32 shift = (nreg >> 4) & 15;
        if (shift < 14) {
            static constexpr int kDiv[8] = {8, 16, 32, 48, 64, 80, 96, 112};
            float freq = 4194304.0f / (float)(kDiv[nreg & 7] << shift);
            psg[3].phase += freq * kInv32768;
            int steps = 0;
            while (psg[3].phase >= 1.0f && steps < 16) {
                psg[3].phase -= 1.0f;
                u16 xr = (psg[3].lfsr ^ (psg[3].lfsr >> 1)) & 1;
                psg[3].lfsr = (u16)((psg[3].lfsr >> 1) | (xr << 14));
                if (nreg & 8) psg[3].lfsr = (u16)((psg[3].lfsr & ~0x40u) | (xr << 6));
                ++steps;
            }
            if (psg[3].phase >= 1.0f) psg[3].phase -= (int)psg[3].phase;
            chS[3] = ((psg[3].lfsr & 1) ? -1.0f : 1.0f) * ((float)psg[3].env_vol / 15.0f);
        }
    }

    const u16 sndL = io[0x80 >> 1], sndH = io[0x82 >> 1];
    const float psgScale = ((sndH & 3) == 0) ? 0.25f : ((sndH & 3) == 1) ? 0.5f : 1.0f;
    chS[3] *= 0.50f; // atenua ruído branco Ch4 para não encobrir música DirectSound
    float pL = 0.0f, pR = 0.0f;
    for (int c = 0; c < 4; ++c) {
        if (sndL & (0x1000 << c)) pL += chS[c];
        if (sndL & (0x0100 << c)) pR += chS[c];
    }
    pL *= ((float)((sndL >> 4) & 7) / 7.0f) * 0.085f * psgScale;
    pR *= ((float)(sndL & 7) / 7.0f) * 0.085f * psgScale;

    // Valor médio de cada canal DirectSound durante a janela de 512 ciclos (ver ds_sum_* em gba_core.hpp).
    float dsL = 0.0f, dsR = 0.0f;
    if (sndH & 0x0300) {
        float a = (sndH & 0x0004) ? (avgA * (0.85f / 128.0f)) : (avgA * (0.425f / 128.0f));
        if (sndH & 0x0200) dsL += a;
        if (sndH & 0x0100) dsR += a;
    }
    if (sndH & 0x3000) {
        float b = (sndH & 0x0008) ? (avgB * (0.85f / 128.0f)) : (avgB * (0.425f / 128.0f));
        if (sndH & 0x2000) dsL += b;
        if (sndH & 0x1000) dsR += b;
    }

    // SOUNDBIAS (0x04000088): centraliza em 0x200 (512 em 10 bits 0..1023), aplica clamp [0..1023] e remove bias
    const float bias = (float)(io[0x88 >> 1] & 0x3FEu);
    auto applyBias = [bias](float s) -> float {
        float dac = bias + s * 512.0f;
        if (dac < 0.0f) dac = 0.0f;
        else if (dac > 1023.0f) dac = 1023.0f;
        float norm = (dac - bias) * (1.0f / 512.0f);
        if (norm > 0.98f) norm = 0.98f;
        else if (norm < -0.98f) norm = -0.98f;
        return norm;
    };
    outL = applyBias(pL + dsL);
    outR = applyBias(pR + dsR);
}

// ---- Audio FIFO & Timers ---------------------------------------------------
void Bus::push_fifo8(int ch, u8 val) {
    SNDLOG((ch ? sndlog::fifoB : sndlog::fifoA) += 1);
    if (ch == 0) {
        if (fifo_a_cnt < 32) {
            fifo_a[fifo_a_wr] = (s8)val;
            fifo_a_wr = (u8)((fifo_a_wr + 1) & 31);
            ++fifo_a_cnt;
        }
    } else {
        if (fifo_b_cnt < 32) {
            fifo_b[fifo_b_wr] = (s8)val;
            fifo_b_wr = (u8)((fifo_b_wr + 1) & 31);
            ++fifo_b_cnt;
        }
    }
}
void Bus::push_fifo16(int ch, u16 val) {
    SNDLOG((ch ? sndlog::fifoB : sndlog::fifoA) += 2);
    if (ch == 0) {
        for (int i = 0; i < 2; ++i) {
            if (fifo_a_cnt < 32) {
                fifo_a[fifo_a_wr] = (s8)((val >> (i * 8)) & 0xFF);
                fifo_a_wr = (u8)((fifo_a_wr + 1) & 31);
                ++fifo_a_cnt;
            }
        }
    } else {
        for (int i = 0; i < 2; ++i) {
            if (fifo_b_cnt < 32) {
                fifo_b[fifo_b_wr] = (s8)((val >> (i * 8)) & 0xFF);
                fifo_b_wr = (u8)((fifo_b_wr + 1) & 31);
                ++fifo_b_cnt;
            }
        }
    }
}

void Bus::push_fifo(int ch, u32 val) {
    SNDLOG((ch ? sndlog::fifoB : sndlog::fifoA) += 4);
    if (ch == 0) {
        for (int i = 0; i < 4; ++i) {
            if (fifo_a_cnt < 32) {
                fifo_a[fifo_a_wr] = (s8)((val >> (i * 8)) & 0xFF);
                fifo_a_wr = (u8)((fifo_a_wr + 1) & 31);
                ++fifo_a_cnt;
            }
        }
    } else {
        for (int i = 0; i < 4; ++i) {
            if (fifo_b_cnt < 32) {
                fifo_b[fifo_b_wr] = (s8)((val >> (i * 8)) & 0xFF);
                fifo_b_wr = (u8)((fifo_b_wr + 1) & 31);
                ++fifo_b_cnt;
            }
        }
    }
}

void Bus::trigger_fifo_dma_for(u32 fifo_addr, int fallback_ch) {
    int chosen = -1;
    for (int ch = 1; ch <= 2; ++ch) {
        u16 ctl = io[((0xB0 + 12 * ch + 10) >> 1)];
        if ((ctl & 0x8000) && (((ctl >> 12) & 3) == 3)) {
            if (dma_[ch].dst == fifo_addr) { chosen = ch; break; }
            if (chosen < 0 && ch == fallback_ch && dma_[ch].dst != 0x040000A0u && dma_[ch].dst != 0x040000A4u)
                chosen = ch;
        }
    }
    SNDLOG(if (chosen < 0) ++sndlog::dmaMiss; else ++sndlog::dmaHit);
    if (chosen < 0) return;
    u32 cidx = (0xB0 + 12 * chosen + 10) >> 1;
    u16 ctl = io[cidx];
    u32& src = dma_[chosen].src;
    int src_inc = (ctl >> 7) & 3;
    s32 step = (src_inc == 2) ? 0 : (src_inc == 1) ? -4 : 4;
    for (int k = 0; k < 4; ++k) {
        write32(fifo_addr, read32(src));
        src += (u32)step;
    }
    if (ctl & 0x4000) request_irq((u16)(Irq::Dma0 << chosen));
    if (!(ctl & 0x200)) io[cidx] &= (u16)~0x8000;
}

float Bus::ds_interp_avg(int ch, int cycles) const {
    const float cur = (float)(ch ? ds_b : ds_a);
    const u16 sndH = io[0x82 >> 1];
    const int ti = (sndH >> (ch ? 14 : 10)) & 1;
    const u16 tc = io[(0x102 >> 1) + 2 * ti];
    // Só com timer ligado, sem cascata e prescaler 1 (o que todo jogo usa para som); senão, degrau puro.
    if ((tc & 0x87) != 0x80) return cur;
    const u32 reload = io[(0x100 >> 1) + 2 * ti];
    const u32 period = 0x10000u - reload;
    if (period < 2) return cur;
    const u32 pos = (u32)timers_[ti].counter - reload;
    if (pos > period) return cur;
    const float prev = (float)(ch ? ds_prev_b : ds_prev_a);
    const float inv = 1.0f / (float)period;
    const float f0 = (float)pos * inv;
    float f1 = f0 + (float)cycles * inv;
    if (f1 > 1.0f) f1 = 1.0f;
    return prev + (cur - prev) * (0.5f * (f0 + f1));
}

void Bus::timer_inc(int i) {
    Timer& t = timers_[i];
    if (++t.counter == 0) {                                  // overflow
        t.counter = io[(0x100 >> 1) + 2 * i];
        if (io[(0x102 >> 1) + 2 * i] & 0x40) request_irq((u16)(Irq::Timer0 << i));
        if (i <= 1) {
            SNDLOG(if (i == 0) ++sndlog::ovf0; else ++sndlog::ovf1);
            u16 sndH = io[0x82 >> 1];
            if ((sndH & 0x0300) && ((sndH >> 10) & 1) == i) {
                if (fifo_a_cnt > 0) {
                    ds_prev_a = ds_a;
                    ds_a = fifo_a[fifo_a_rd];
                    fifo_a_rd = (u8)((fifo_a_rd + 1) & 31);
                    --fifo_a_cnt;
                }
                if (fifo_a_cnt <= 16) trigger_fifo_dma_for(0x040000A0u, 1);
            }
            if ((sndH & 0x3000) && ((sndH >> 14) & 1) == i) {
                if (fifo_b_cnt > 0) {
                    ds_prev_b = ds_b;
                    ds_b = fifo_b[fifo_b_rd];
                    fifo_b_rd = (u8)((fifo_b_rd + 1) & 31);
                    --fifo_b_cnt;
                }
                if (fifo_b_cnt <= 16) trigger_fifo_dma_for(0x040000A4u, 2);
            }
        }
        if (i < 3 && (io[(0x102 >> 1) + 2 * (i + 1)] & 0x84) == 0x84) timer_inc(i + 1);  // cascata
    }
}

void Bus::tick_timers(int cycles) {
    u8 mask = active_timers_mask;
    if (!mask) return;
    // Os períodos são potências de 2 (1, 64, 256, 1024 ciclos). Em vez de somar 1 tique por vez
    // (com prescaler 1 isso era uma chamada por ciclo de CPU, ~16 milhões por segundo nos jogos que
    // usam o timer para o som), soma todos os tiques de uma vez e só para nos estouros.
    static constexpr u32 kShift[4] = {0, 6, 8, 10};
    for (int i = 0; mask; ++i, mask >>= 1) {
        if (!(mask & 1u)) continue;
        const u32 sh = kShift[io[(0x102 >> 1) + 2 * i] & 3];
        Timer& t = timers_[i];
        t.acc += (u32)cycles;
        u32 ticks = t.acc >> sh;
        t.acc &= (1u << sh) - 1u;
        while (ticks) {
            const u32 room = 0x10000u - t.counter;   // tiques até estourar
            if (ticks < room) { t.counter = (u16)(t.counter + ticks); break; }
            ticks -= room;
            t.counter = 0xFFFF;
            timer_inc(i);                             // estouro: recarga, IRQ, FIFO de som e cascata
        }
    }
}

int Bus::next_timer_event(int limit) const {
    u8 mask = active_timers_mask;
    if (!mask) return limit;
    static constexpr u32 period[4] = {1, 64, 256, 1024};
    int best = limit;
    for (int i = 0; mask; ++i, mask >>= 1) {
        if (!(mask & 1u)) continue;
        u16 ctl = io[(0x102 >> 1) + 2 * i];
        u32 p = period[ctl & 3];
        u32 rem_ticks = 0x10000u - timers_[i].counter;
        u64 rem_cyc = (u64)rem_ticks * p - timers_[i].acc;
        if (rem_cyc < (u64)best) best = std::max(1, (int)rem_cyc);
    }
    return best;
}

// ---- DMA -------------------------------------------------------------------
void Bus::latch_dma_src_dst(int i) {
    u32 b = (0xB0 + 12 * i) >> 1;
    dma_[i].src = (io[b] | ((u32)io[b + 1] << 16)) & (i == 0 ? 0x07FFFFFFu : 0x0FFFFFFFu);
    dma_[i].dst = (io[b + 2] | ((u32)io[b + 3] << 16)) & (i == 3 ? 0x0FFFFFFFu : 0x07FFFFFFu);
}
void Bus::latch_dma_count(int i) {
    u32 b = (0xB0 + 12 * i) >> 1;
    u32 n = io[b + 4] & (i == 3 ? 0xFFFFu : 0x3FFFu);
    dma_[i].count = n ? n : (i == 3 ? 0x10000u : 0x4000u);
}

void Bus::run_dma(int i) {
    Dma& d = dma_[i];
    if (i == 3 && has_eeprom_ && (d.dst >> 24) == 0xD) {
        if (d.count == 17 || d.count == 81) eeprom_is_14bit_ = true;
        else if (d.count == 9 || d.count == 73) eeprom_is_14bit_ = false;
    }
    const u32 cidx = ((0xB0 + 12 * i) >> 1) + 5;
    u16 ctl = io[cidx];
    bool w32 = ctl & 0x400;
    int dctl = (ctl >> 5) & 3, sctl = (ctl >> 7) & 3;
    u32 step = w32 ? 4 : 2;
    for (u32 n = d.count; n; --n) {
        if (w32) write32(d.dst, read32(d.src)); else write16(d.dst, read16(d.src));
        d.src += sctl == 0 ? step : sctl == 1 ? (u32)-(s32)step : 0;
        d.dst += (dctl == 0 || dctl == 3) ? step : dctl == 1 ? (u32)-(s32)step : 0;
    }
    if (ctl & 0x4000) request_irq((u16)(Irq::Dma0 << i));
    if ((ctl & 0x200) && ((ctl >> 12) & 3) != 0) {           // repeat
        latch_dma_count(i);
        if (dctl == 3) { u32 b = (0xB0 + 12 * i) >> 1;
            d.dst = (io[b + 2] | ((u32)io[b + 3] << 16)) & (i == 3 ? 0x0FFFFFFFu : 0x07FFFFFFu); }
    } else io[cidx] &= (u16)~0x8000;
}

void Bus::trigger_dma(int timing) {
    for (int i = 0; i < 4; ++i) {
        u16 ctl = io[((0xB0 + 12 * i) >> 1) + 5];
        if ((ctl & 0x8000) && ((ctl >> 12) & 3) == timing) run_dma(i);
    }
}

// ============================================================================
//  CPU
// ============================================================================
int CPU::bank_of(u32 m) {
    switch (m & 0x1F) {
        case 0x11: return 1;  // FIQ
        case 0x12: return 2;  // IRQ
        case 0x13: return 3;  // SVC
        case 0x17: return 4;  // ABT
        case 0x1B: return 5;  // UND
        default:   return 0;  // USR / SYS
    }
}

void CPU::switch_mode(u32 m) {
    int o = bank_of(cpsr), n = bank_of(m);
    cpsr = (cpsr & ~0x1Fu) | (m & 0x1F);
    if (o == n) return;
    bank_sp_[o] = r[13]; bank_lr_[o] = r[14];
    if (o == 1) { for (int i = 0; i < 5; ++i) { fiq_hi_[i] = r[8 + i]; r[8 + i] = usr_hi_[i]; } }
    if (n == 1) { for (int i = 0; i < 5; ++i) { usr_hi_[i] = r[8 + i]; r[8 + i] = fiq_hi_[i]; } }
    r[13] = bank_sp_[n]; r[14] = bank_lr_[n];
}

u32& CPU::user_reg(int i) {
    int b = bank_of(cpsr);
    if (b == 0) return r[i];
    if (i == 13) return bank_sp_[0];
    if (i == 14) return bank_lr_[0];
    if (i >= 8 && i <= 12 && b == 1) return usr_hi_[i - 8];
    return r[i];
}

u32 CPU::cur_spsr() const { int b = bank_of(cpsr); return b ? spsr_[b] : cpsr; }

void CPU::restore_spsr() {
    int b = bank_of(cpsr);
    if (!b) return;
    u32 s = spsr_[b];
    cpsr = (s & ~0x1Fu) | (cpsr & 0x1F);
    switch_mode(s & 0x1F);
}

void CPU::msr(u32 op, u32 val) {
    u32 mask = 0;
    if (op & 0x80000) mask |= 0xFF000000u;   // campo f (flags)
    if (op & 0x10000) mask |= 0x000000FFu;   // campo c (controle)
    if (op & (1u << 22)) {
        int b = bank_of(cpsr);
        if (b) spsr_[b] = (spsr_[b] & ~mask) | (val & mask);
    } else {
        if (bank_of(cpsr) == 0 && (cpsr & 0x1F) == 0x10) mask &= 0xFF000000u;  // USR só altera flags
        u32 n = (cpsr & ~mask) | (val & mask);
        cpsr = (n & ~0x1Fu) | (cpsr & 0x1F);
        switch_mode(n & 0x1F);
    }
}

void CPU::enter_exception(u32 mode, u32 vector, u32 ret) {
    u32 old = cpsr;
    switch_mode(mode);
    spsr_[bank_of(mode)] = old;
    r[14] = ret;
    cpsr = (cpsr & ~0x20u) | 0x80;            // ARM state, IRQs mascaradas
    r[15] = vector;
}

void CPU::reset(bool skip_bios) {
    for (auto& x : r) x = 0;
    for (int i = 0; i < 6; ++i) bank_sp_[i] = bank_lr_[i] = spsr_[i] = 0;
    wait_mask_ = 0;
    wait_pc_ = 0;
    if (skip_bios || !bus.bios_loaded) {
        cpsr = 0x1F;                                   // SYS
        r[13] = 0x03007F00; bank_sp_[2] = 0x03007FA0; bank_sp_[3] = 0x03007FE0;
        r[15] = 0x08000000;
    } else {
        cpsr = 0xD3;                                   // SVC, IRQ/FIQ off
        r[15] = 0;
    }
}

bool CPU::check_cond(u32 c) const {
    bool N = cpsr >> 31, Z = (cpsr >> 30) & 1, C = (cpsr >> 29) & 1, V = (cpsr >> 28) & 1;
    switch (c) {
        case 0: return Z;   case 1: return !Z;
        case 2: return C;   case 3: return !C;
        case 4: return N;   case 5: return !N;
        case 6: return V;   case 7: return !V;
        case 8: return C && !Z;  case 9: return !C || Z;
        case 10: return N == V;  case 11: return N != V;
        case 12: return !Z && N == V;  case 13: return Z || N != V;
        case 14: return true;
        default: return false;
    }
}

void CPU::set_nz(u32 v) {
    cpsr = (cpsr & 0x3FFFFFFFu) | (v & 0x80000000u) | (v == 0 ? 0x40000000u : 0);
}

u32 CPU::alu_add(u32 a, u32 b, u32 c, bool s) {
    u64 full = (u64)a + b + c;
    u32 res = (u32)full;
    if (s) {
        set_nz(res);
        set_c(full >> 32);
        bool v = (~(a ^ b) & (a ^ res)) >> 31;
        cpsr = (cpsr & ~(1u << 28)) | ((u32)v << 28);
    }
    return res;
}

u32 CPU::shift(u32 type, u32 v, u32 amt, bool& c, bool imm) {
    switch (type) {
        case 0:  // LSL
            if (amt == 0) return v;
            if (amt < 32) { c = (v >> (32 - amt)) & 1; return v << amt; }
            if (amt == 32) { c = v & 1; return 0; }
            c = false; return 0;
        case 1:  // LSR
            if (imm && amt == 0) amt = 32;
            if (amt == 0) return v;
            if (amt < 32) { c = (v >> (amt - 1)) & 1; return v >> amt; }
            if (amt == 32) { c = v >> 31; return 0; }
            c = false; return 0;
        case 2:  // ASR
            if (imm && amt == 0) amt = 32;
            if (amt == 0) return v;
            if (amt < 32) { c = (v >> (amt - 1)) & 1; return (u32)((s32)v >> amt); }
            c = v >> 31; return (u32)((s32)v >> 31);
        default: {  // ROR / RRX
            if (imm && amt == 0) { bool nc = v & 1; u32 res = (v >> 1) | ((u32)c << 31); c = nc; return res; }
            if (amt == 0) return v;
            amt &= 31;
            if (amt == 0) { c = v >> 31; return v; }
            u32 res = ror32(v, amt); c = res >> 31; return res;
        }
    }
}

void CPU::bx(u32 t) {
    if (t & 1) { cpsr |= 0x20; r[15] = t & ~1u; }
    else       { cpsr &= ~0x20u; r[15] = t & ~3u; }
    cycles_ += 2;
}

void CPU::undefined() { enter_exception(0x1B, 0x04, r[15]); }

// ---- SWI (HLE de algumas funções da BIOS) -----------------------------------
void CPU::do_swi(u32 n) {
    SNDLOG(++sndlog::swi[n & 0xFF]);
    if (!bus.bios_loaded && swi_hle(n)) {
        bus.last_bios_op = 0xE3A02004u;
        return;
    }
    enter_exception(0x13, 0x08, r[15]);
}

bool CPU::swi_hle(u32 n) {
    switch (n) {
        case 0x00: {                                                     // SoftReset
            u8 flag = bus.read8(0x03007FFA);
            std::fill(bus.iwram.end() - 0x200, bus.iwram.end(), 0);
            for (int i = 0; i < 15; ++i) r[i] = 0;
            cpsr = 0x1F;
            r[13] = 0x03007F00; bank_sp_[2] = 0x03007FA0; bank_sp_[3] = 0x03007FE0;
            r[15] = flag ? 0x02000000u : 0x08000000u;
            return true;
        }
        case 0x01: {                                                     // RegisterRamReset
            u32 f = r[0];
            if (f & 0x01) bus.ewram.fill(0);
            if (f & 0x02) std::fill(bus.iwram.begin(), bus.iwram.end() - 0x200, 0);
            if (f & 0x04) { bus.pal.fill(0); bus.refresh_pal32(); }
            if (f & 0x08) bus.vram.fill(0);
            if (f & 0x10) bus.oam.fill(0);
            if (f & 0x40) {
                for (u32 a = 0x60; a < 0x88; a += 2) bus.io[a >> 1] = 0;
                bus.io[0x88 >> 1] = 0x0200;
                for (auto& c : bus.psg) c = Bus::PsgCh{};
                bus.fifo_a_rd = bus.fifo_a_wr = bus.fifo_a_cnt = 0;
                bus.fifo_b_rd = bus.fifo_b_wr = bus.fifo_b_cnt = 0;
                bus.ds_a = bus.ds_b = bus.ds_prev_a = bus.ds_prev_b = 0;
            }
            if (f & 0x80) {
                for (u32 a = 0; a < 0x60; a += 2) bus.io[a >> 1] = 0;
                bus.io[0] = 0x0080; // BIOS RegisterRamReset mantém Forced Blank ativo em DISPCNT
                bus.bg2_ref_x = bus.bg2_ref_y = bus.bg3_ref_x = bus.bg3_ref_y = 0;
                bus.io[0x20 >> 1] = 0x0100; bus.io[0x26 >> 1] = 0x0100;
                bus.io[0x30 >> 1] = 0x0100; bus.io[0x36 >> 1] = 0x0100;
            }
            return true;
        }
        case 0x02: bus.halted = true; return true;                       // Halt
        case 0x04: case 0x05: {                                          // IntrWait / VBlankIntrWait
            u32 flags = n == 5 ? 1 : r[1];
            bool discard = n == 5 ? true : r[0] != 0;
            if (discard) bus.write16(0x03007FF8, bus.read16(0x03007FF8) & ~flags);
            bus.io[kIME >> 1] = 1;
            cpsr &= ~0x80u;
            wait_mask_ = (u16)flags;
            wait_pc_ = r[15];
            return true;
        }
        case 0x06: case 0x07: {                                          // Div / DivArm
            s32 num = (s32)(n == 6 ? r[0] : r[1]), den = (s32)(n == 6 ? r[1] : r[0]);
            if (den == 0) { r[0] = num < 0 ? (u32)-1 : 1; r[1] = (u32)num; r[3] = 1; }
            else if (num == INT32_MIN && den == -1) { r[0] = 0x80000000u; r[1] = 0; r[3] = 0x80000000u; }
            else { s32 q = num / den; r[0] = (u32)q; r[1] = (u32)(num % den); r[3] = (u32)(q < 0 ? -q : q); }
            return true;
        }
        case 0x08: r[0] = (u32)std::sqrt((double)r[0]); return true;     // Sqrt
        case 0x09: {                                                     // ArcTan
            double x = (double)(s16)r[0] / 16384.0;
            r[0] = (u32)(s32)(std::atan(x) * (16384.0 / 1.5707963267948966));
            return true;
        }
        case 0x0A: {                                                     // ArcTan2
            s16 x = (s16)r[0], y = (s16)r[1];
            double ang = std::atan2((double)y, (double)x);
            if (ang < 0.0) ang += 6.283185307179586;
            r[0] = (u32)(ang * (65536.0 / 6.283185307179586)) & 0xFFFFu;
            return true;
        }
        case 0x0B: {                                                     // CpuSet
            u32 src = r[0], dst = r[1], len = r[2] & 0x1FFFFF;
            bool fill = r[2] & (1u << 24), w32 = r[2] & (1u << 26);
            u32 val = w32 ? bus.read32(src) : bus.read16(src);
            for (u32 i = 0; i < len; ++i) {
                if (w32) { bus.write32(dst, fill ? val : bus.read32(src)); src += 4; dst += 4; }
                else     { bus.write16(dst, (u16)(fill ? val : bus.read16(src))); src += 2; dst += 2; }
            }
            return true;
        }
        case 0x0C: {                                                     // CpuFastSet
            u32 src = r[0], dst = r[1], len = ((r[2] & 0x1FFFFF) + 7) & ~7u;
            bool fill = r[2] & (1u << 24);
            u32 val = bus.read32(src);
            for (u32 i = 0; i < len; ++i) {
                bus.write32(dst, fill ? val : bus.read32(src));
                src += 4; dst += 4;
            }
            return true;
        }
        case 0x0D: r[0] = 0xBAAE187Fu; return true;                      // GetBiosChecksum
        case 0x0E: {                                                     // BgAffineSet
            u32 src = r[0], dst = r[1], cnt = r[2];
            for (u32 i = 0; i < cnt; ++i) {
                s32 cx = (s32)bus.read32(src), cy = (s32)bus.read32(src + 4);
                s16 dx = (s16)bus.read16(src + 8), dy = (s16)bus.read16(src + 10);
                s16 sx = (s16)bus.read16(src + 12), sy = (s16)bus.read16(src + 14);
                double rad = ((double)bus.read16(src + 16) / 65536.0) * 6.283185307179586;
                double cs = std::cos(rad), sn = std::sin(rad);
                s16 pa = (s16)(sx * cs), pb = (s16)(-sx * sn), pc = (s16)(sy * sn), pd = (s16)(sy * cs);
                bus.write16(dst + 0, (u16)pa); bus.write16(dst + 2, (u16)pb);
                bus.write16(dst + 4, (u16)pc); bus.write16(dst + 6, (u16)pd);
                bus.write32(dst + 8, (u32)(cx - (pa * dx + pb * dy)));
                bus.write32(dst + 12, (u32)(cy - (pc * dx + pd * dy)));
                src += 20; dst += 16;
            }
            return true;
        }
        case 0x0F: {                                                     // ObjAffineSet
            u32 src = r[0], dst = r[1], cnt = r[2], off = r[3];
            for (u32 i = 0; i < cnt; ++i) {
                s16 sx = (s16)bus.read16(src), sy = (s16)bus.read16(src + 2);
                double rad = ((double)bus.read16(src + 4) / 65536.0) * 6.283185307179586;
                double cs = std::cos(rad), sn = std::sin(rad);
                bus.write16(dst, (u16)(s16)(sx * cs)); dst += off;
                bus.write16(dst, (u16)(s16)(-sx * sn)); dst += off;
                bus.write16(dst, (u16)(s16)(sy * sn)); dst += off;
                bus.write16(dst, (u16)(s16)(sy * cs)); dst += off;
                src += 8;
            }
            return true;
        }
        case 0x10: {                                                     // BitUnPack
            u32 src = r[0], dst = r[1], info = r[2];
            u16 srcLen = bus.read16(info);
            u8 sbpp = bus.read8(info + 2), dbpp = bus.read8(info + 3);
            u32 doff = bus.read32(info + 4);
            bool zero = (doff & 0x80000000u) != 0; doff &= 0x7FFFFFFFu;
            if (!sbpp || !dbpp) return true;
            u32 w = 0, mask = (1u << sbpp) - 1; int bit = 0;
            for (u16 i = 0; i < srcLen; ++i) {
                u8 b = bus.read8(src + i);
                for (int s = 0; s < 8; s += sbpp) {
                    u32 v = (b >> s) & mask;
                    if (v || zero) v += doff;
                    w |= (v << bit); bit += dbpp;
                    if (bit >= 32) { bus.write32(dst, w); dst += 4; w = 0; bit = 0; }
                }
            }
            if (bit > 0) bus.write32(dst, w);
            return true;
        }
        case 0x11: case 0x12: {                                          // LZ77UnCompWram / Vram
            u32 src = r[0], dst = r[1];
            u32 hdr = (u32)bus.read8(src) | ((u32)bus.read8(src + 1) << 8)
                    | ((u32)bus.read8(src + 2) << 16) | ((u32)bus.read8(src + 3) << 24);
            u32 rem = hdr >> 8; src += 4;
            bool is16 = (n == 0x12);
            u8 win[4096]{};
            u32 pos = 0; u8 half = 0;
            auto emit = [&](u8 b) {
                win[pos & 4095u] = b;
                if (!is16) bus.write8(dst + pos, b);
                else { if (!(pos & 1)) half = b; else bus.write16(dst + pos - 1, (u16)(half | (b << 8))); }
                ++pos;
            };
            while (pos < rem) {
                u8 fl = bus.read8(src++);
                for (int b = 7; b >= 0 && pos < rem; --b) {
                    if (fl & (1u << b)) {
                        u8 b1 = bus.read8(src++), b2 = bus.read8(src++);
                        u32 len = (b1 >> 4) + 3, disp = (((b1 & 0xF) << 8) | b2) + 1;
                        for (u32 k = 0; k < len && pos < rem; ++k) emit(win[(pos - disp) & 4095u]);
                    } else emit(bus.read8(src++));
                }
            }
            if (is16 && (pos & 1)) bus.write16(dst + pos - 1, (u16)half);
            return true;
        }
        case 0x13: {                                                     // HuffUnComp
            u32 src = r[0], dst = r[1];
            u32 hdr = (u32)bus.read8(src) | ((u32)bus.read8(src + 1) << 8)
                    | ((u32)bus.read8(src + 2) << 16) | ((u32)bus.read8(src + 3) << 24);
            u32 bitSize = hdr & 0xF;
            u32 rem = hdr >> 8;
            if (bitSize != 4 && bitSize != 8) return true;
            u32 treeSize = ((u32)bus.read8(src + 4) + 1) * 2;
            u32 treeBase = src + 5;
            u32 dataPos = src + 4 + treeSize;
            u32 nodeOff = 0, outWord = 0;
            int outBits = 0;
            u32 written = 0;
            while (written < rem) {
                u32 w = (u32)bus.read8(dataPos) | ((u32)bus.read8(dataPos + 1) << 8)
                      | ((u32)bus.read8(dataPos + 2) << 16) | ((u32)bus.read8(dataPos + 3) << 24);
                dataPos += 4;
                for (int b = 31; b >= 0 && written < rem; --b) {
                    u8 node = bus.read8(treeBase + nodeOff);
                    u32 dir = (w >> b) & 1u;
                    bool leaf = dir ? ((node & 0x40) != 0) : ((node & 0x80) != 0);
                    u32 nodeAddr = treeBase + nodeOff;
                    u32 nextAddr = (nodeAddr & ~1u) + (((u32)(node & 0x3F) + 1u) * 2u) + dir;
                    if (leaf) {
                        u8 val = bus.read8(nextAddr);
                        outWord |= (u32)val << outBits;
                        outBits += (int)bitSize;
                        if (outBits >= 32) {
                            bus.write32(dst + written, outWord);
                            written += 4;
                            outWord = 0;
                            outBits = 0;
                        }
                        nodeOff = 0;
                    } else {
                        nodeOff = nextAddr - treeBase;
                    }
                }
            }
            if (outBits > 0) bus.write32(dst + written, outWord);
            return true;
        }
        case 0x14: case 0x15: {                                          // RLUnCompWram / Vram
            u32 src = r[0], dst = r[1];
            u32 hdr = (u32)bus.read8(src) | ((u32)bus.read8(src + 1) << 8)
                    | ((u32)bus.read8(src + 2) << 16) | ((u32)bus.read8(src + 3) << 24);
            u32 rem = hdr >> 8; src += 4;
            bool is16 = (n == 0x15);
            u32 pos = 0; u8 half = 0;
            auto emit = [&](u8 b) {
                if (!is16) bus.write8(dst + pos, b);
                else { if (!(pos & 1)) half = b; else bus.write16(dst + pos - 1, (u16)(half | (b << 8))); }
                ++pos;
            };
            while (pos < rem) {
                u8 fl = bus.read8(src++);
                if (fl & 0x80) {
                    u32 len = (fl & 0x7F) + 3; u8 b = bus.read8(src++);
                    for (u32 k = 0; k < len && pos < rem; ++k) emit(b);
                } else {
                    u32 len = (fl & 0x7F) + 1;
                    for (u32 k = 0; k < len && pos < rem; ++k) emit(bus.read8(src++));
                }
            }
            if (is16 && (pos & 1)) bus.write16(dst + pos - 1, (u16)half);
            return true;
        }
        case 0x16: case 0x17: {                                          // Diff8bitUnFilterWram / Vram
            u32 src = r[0], dst = r[1];
            u32 hdr = (u32)bus.read8(src) | ((u32)bus.read8(src + 1) << 8)
                    | ((u32)bus.read8(src + 2) << 16) | ((u32)bus.read8(src + 3) << 24);
            u32 rem = hdr >> 8; src += 4;
            bool is16 = (n == 0x17);
            u8 prev = 0, half = 0;
            for (u32 pos = 0; pos < rem; ++pos) {
                prev = (u8)(prev + bus.read8(src++));
                if (!is16) bus.write8(dst + pos, prev);
                else { if (!(pos & 1)) half = prev; else bus.write16(dst + pos - 1, (u16)(half | (prev << 8))); }
            }
            return true;
        }
        case 0x18: {                                                     // Diff16bitUnFilter
            u32 src = r[0], dst = r[1];
            u32 rem = bus.read32(src) >> 8; src += 4;
            u16 prev = 0;
            for (u32 pos = 0; pos + 1 < rem; pos += 2) {
                prev = (u16)(prev + bus.read16(src));
                bus.write16(dst + pos, prev);
                src += 2;
            }
            return true;
        }
        case 0x19: {                                                     // SoundBias
            bus.io[0x88 >> 1] = r[0] ? 0x0200u : 0x0000u;
            return true;
        }
        case 0x1F: {                                                     // MidiKey2Freq
            u32 wa = r[0];
            u8 mk = (u8)(r[1] & 0xFF);
            u8 fp = (u8)(r[2] & 0xFF);
            u32 baseFreq = bus.read32(wa + 4);
            double semi = ((double)(180 - mk) - ((double)fp / 256.0)) / 12.0;
            r[0] = (u32)((double)baseFreq * std::pow(2.0, -semi));
            return true;
        }
        default: return false;   // vira exceção SVC -> "movs pc, lr" na BIOS stub
    }
}

// ---- Loop principal ----------------------------------------------------------
int CPU::step() {
    if (bus.halted) {
        if (!(bus.io[kIE >> 1] & bus.io[kIF >> 1] & 0x3FFF)) return 4;
        bus.halted = false;
    }
    if (!(cpsr & 0x80) && bus.ime() && bus.irq_pending()) {
        enter_exception(0x12, 0x18, r[15] + 4);
        return 3;
    }
    if (wait_mask_ && r[15] == wait_pc_) {
        u16 f = bus.read16(0x03007FF8);
        if (f & wait_mask_) { bus.write16(0x03007FF8, f & ~wait_mask_); wait_mask_ = 0; }
        else { bus.halted = true; return 4; }
    }
    cycles_ = 1;
    u32 pc = r[15];
    bus.cpu_pc = pc;
    bus.cpu_thumb = thumb();
    if (thumb()) {
        u16 op = bus.read16(pc);
        if (pc < 0x4000) bus.last_bios_op = (u32)op | ((u32)op << 16);
        r[15] = pc + 2;
        exec_thumb(op);
    } else {
        u32 op = bus.read32(pc);
        if (pc < 0x4000) bus.last_bios_op = op;
        r[15] = pc + 4;
        u32 cond = op >> 28;
        if (cond == 14 || check_cond(cond)) exec_arm(op);
    }
    return cycles_;
}

// ============================================================================
//  ARM (Tabela O(1) 4096 entradas via bits [27:20] e [7:4])
// ============================================================================
CPU::ArmHandler CPU::arm_lut_[4096]{};
CPU::ThumbHandler CPU::thumb_lut_[1024]{};
bool CPU::tables_init_ = false;

CPU::CPU(Bus& b) : bus(b) {
    if (!tables_init_) init_tables();
}

void CPU::arm_bx(CPU& c, u32 op) { if ((op & 0x0FFFFFF0u) == 0x012FFF10u) c.bx(c.get(op & 15)); else c.data_proc(op); }
void CPU::arm_mul(CPU& c, u32 op) { c.mul(op); }
void CPU::arm_mull(CPU& c, u32 op) { c.mul_long(op); }
void CPU::arm_swp(CPU& c, u32 op) { if ((op & 0x0FB00FF0u) == 0x01000090u) c.swp(op); else c.undefined(); }
void CPU::arm_half(CPU& c, u32 op) { c.halfword_transfer(op); }
void CPU::arm_dp(CPU& c, u32 op) { c.data_proc(op); }
void CPU::arm_ldst(CPU& c, u32 op) { c.single_transfer(op); }
void CPU::arm_ldm(CPU& c, u32 op) { c.block_transfer(op); }
void CPU::arm_b(CPU& c, u32 op) {
    s32 off = (s32)(op << 8) >> 6;
    if (op & (1u << 24)) c.r[14] = c.r[15];
    c.r[15] = (c.r[15] + 4 + (u32)off) & ~3u;
    c.cycles_ += 2;
    if (!(op & (1u << 24))) c.note_backward_branch(c.bus.cpu_pc, c.r[15]);
}
void CPU::arm_swi(CPU& c, u32 op) { c.do_swi((op >> 16) & 0xFF); }
void CPU::arm_und(CPU& c, u32) { c.undefined(); }

void CPU::th_shift(CPU& c, u16 op) {
    bool cy = c.flag_c();
    u32 res = c.shift((op >> 11) & 3, c.r[(op >> 3) & 7], (op >> 6) & 31, cy, true);
    c.r[op & 7] = res; c.set_nz(res); c.set_c(cy);
}
void CPU::th_addsub(CPU& c, u16 op) {
    u32 a = c.r[(op >> 3) & 7];
    u32 b = (op & (1u << 10)) ? (u32)((op >> 6) & 7) : c.r[(op >> 6) & 7];
    c.r[op & 7] = (op & (1u << 9)) ? c.alu_add(a, ~b, 1, true) : c.alu_add(a, b, 0, true);
}
void CPU::th_imm8(CPU& c, u16 op) {
    int rd = (op >> 8) & 7; u32 imm = op & 0xFF;
    switch ((op >> 11) & 3) {
        case 0: c.r[rd] = imm; c.set_nz(imm); break;
        case 1: c.alu_add(c.r[rd], ~imm, 1, true); break;
        case 2: c.r[rd] = c.alu_add(c.r[rd], imm, 0, true); break;
        default: c.r[rd] = c.alu_add(c.r[rd], ~imm, 1, true); break;
    }
}
void CPU::th_alu(CPU& c, u16 op) {
    int rd = op & 7; u32 a = c.r[rd], b = c.r[(op >> 3) & 7], res = 0;
    bool cy = c.flag_c(), wb = true;
    switch ((op >> 6) & 15) {
        case 0x0: res = a & b; c.set_nz(res); break;
        case 1: res = a ^ b; c.set_nz(res); break;
        case 0x2: res = c.shift(0, a, b & 0xFF, cy, false); c.set_nz(res); c.set_c(cy); c.cycles_++; break;
        case 0x3: res = c.shift(1, a, b & 0xFF, cy, false); c.set_nz(res); c.set_c(cy); c.cycles_++; break;
        case 0x4: res = c.shift(2, a, b & 0xFF, cy, false); c.set_nz(res); c.set_c(cy); c.cycles_++; break;
        case 0x5: res = c.alu_add(a, b, c.flag_c(), true); break;
        case 0x6: res = c.alu_add(a, ~b, c.flag_c(), true); break;
        case 0x7: res = c.shift(3, a, b & 0xFF, cy, false); c.set_nz(res); c.set_c(cy); c.cycles_++; break;
        case 0x8: c.set_nz(a & b); wb = false; break;
        case 0x9: res = c.alu_add(0, ~b, 1, true); break;
        case 0xA: c.alu_add(a, ~b, 1, true); wb = false; break;
        case 0xB: c.alu_add(a, b, 0, true); wb = false; break;
        case 0xC: res = a | b; c.set_nz(res); break;
        case 0xD: res = a * b; c.set_nz(res); c.cycles_ += 2; break;
        case 0xE: res = a & ~b; c.set_nz(res); break;
        default:  res = ~b; c.set_nz(res); break;
    }
    if (wb) c.r[rd] = res;
}
void CPU::th_hireg(CPU& c, u16 op) {
    int rs = (op >> 3) & 15, rd = (op & 7) | ((op >> 4) & 8);
    switch ((op >> 8) & 3) {
        case 0: { u32 v = c.get(rd) + c.get(rs); if (rd == 15) { c.set_pc(v); c.cycles_ += 2; } else c.r[rd] = v; break; }
        case 1: c.alu_add(c.get(rd), ~c.get(rs), 1, true); break;
        case 2: { u32 v = c.get(rs); if (rd == 15) { c.set_pc(v); c.cycles_ += 2; } else c.r[rd] = v; break; }
        default: c.bx(c.get(rs)); break;
    }
}
void CPU::th_ldrpc(CPU& c, u16 op) {
    c.r[(op >> 8) & 7] = c.bus.read32((c.get(15) & ~2u) + (u32)(op & 0xFF) * 4);
    c.cycles_ += 2;
}
void CPU::th_ldst_reg(CPU& c, u16 op) {
    u32 ro = c.r[(op >> 6) & 7], rb = c.r[(op >> 3) & 7], addr = rb + ro;
    int rd = op & 7;
    if (!(op & 0x200)) {
        bool l = op & 0x800, b = op & 0x400;
        if (l) c.r[rd] = b ? c.bus.read8(addr) : ror32(c.bus.read32(addr & ~3u), (addr & 3) * 8);
        else if (b) c.bus.write8(addr, (u8)c.r[rd]);
        else c.bus.write32(addr, c.r[rd]);
    } else {
        switch ((op >> 10) & 3) {
            case 0: c.bus.write16(addr, (u16)c.r[rd]); break;
            case 1: c.r[rd] = (u32)(s32)(s8)c.bus.read8(addr); break;
            case 2: c.r[rd] = ror32(c.bus.read16(addr & ~1u), (addr & 1) * 8); break;
            default: c.r[rd] = (addr & 1) ? (u32)(s32)(s8)c.bus.read8(addr)
                                          : (u32)(s32)(s16)c.bus.read16(addr); break;
        }
    }
    c.cycles_ += 1;
}
void CPU::th_ldst_imm(CPU& c, u16 op) {
    u32 off = (op >> 6) & 31, rb = c.r[(op >> 3) & 7];
    int rd = op & 7; bool b = op & 0x1000, l = op & 0x800;
    if (b) { u32 a = rb + off; if (l) c.r[rd] = c.bus.read8(a); else c.bus.write8(a, (u8)c.r[rd]); }
    else { u32 a = rb + off * 4;
           if (l) c.r[rd] = ror32(c.bus.read32(a & ~3u), (a & 3) * 8); else c.bus.write32(a, c.r[rd]); }
    c.cycles_ += 1;
}
void CPU::th_ldsth_sp(CPU& c, u16 op) {
    if (!(op & 0x1000)) {
        u32 a = c.r[(op >> 3) & 7] + ((op >> 6) & 31) * 2; int rd = op & 7;
        if (op & 0x800) c.r[rd] = ror32(c.bus.read16(a & ~1u), (a & 1) * 8);
        else c.bus.write16(a, (u16)c.r[rd]);
    } else {
        int rd = (op >> 8) & 7; u32 a = c.r[13] + (u32)(op & 0xFF) * 4;
        if (op & 0x800) c.r[rd] = ror32(c.bus.read32(a & ~3u), (a & 3) * 8);
        else c.bus.write32(a, c.r[rd]);
    }
    c.cycles_ += 1;
}
void CPU::th_add_pcsp(CPU& c, u16 op) {
    int rd = (op >> 8) & 7; u32 imm = (u32)(op & 0xFF) * 4;
    c.r[rd] = (op & 0x800) ? c.r[13] + imm : (c.get(15) & ~2u) + imm;
}
void CPU::th_sp_pushpop(CPU& c, u16 op) {
    if ((op & 0x0F00u) == 0) {
        u32 off = (u32)(op & 0x7F) * 4;
        c.r[13] += (op & 0x80) ? (u32)-(s32)off : off;
    } else if ((op & 0x0600u) == 0x0400u) {
        bool l = op & 0x800, extra = op & 0x100; u32 list = op & 0xFF;
        if (!l) {
            u32 addr = c.r[13] - 4 * (popcnt(list) + extra); c.r[13] = addr;
            for (int i = 0; i < 8; ++i) if (list & (1u << i)) { c.bus.write32(addr, c.r[i]); addr += 4; ++c.cycles_; }
            if (extra) c.bus.write32(addr, c.r[14]);
        } else {
            u32 addr = c.r[13];
            for (int i = 0; i < 8; ++i) if (list & (1u << i)) { c.r[i] = c.bus.read32(addr); addr += 4; ++c.cycles_; }
            if (extra) { c.r[15] = c.bus.read32(addr) & ~1u; addr += 4; c.cycles_ += 2; }
            c.r[13] = addr;
        }
    } else c.undefined();
}
void CPU::th_ldm(CPU& c, u16 op) {
    int rb = (op >> 8) & 7; u32 list = op & 0xFF; bool l = op & 0x800;
    u32 addr = c.r[rb];
    if (!list) {
        if (l) c.r[15] = c.bus.read32(addr) & ~1u; else c.bus.write32(addr, c.r[15] + 4);
        c.r[rb] += 0x40; return;
    }
    for (int i = 0; i < 8; ++i) if (list & (1u << i)) {
        if (l) c.r[i] = c.bus.read32(addr & ~3u); else c.bus.write32(addr & ~3u, c.r[i]);
        addr += 4; ++c.cycles_;
    }
    if (!(l && (list & (1u << rb)))) c.r[rb] = addr;
}
void CPU::th_bcond_swi(CPU& c, u16 op) {
    u32 cond = (op >> 8) & 15;
    if (cond == 15) { c.do_swi(op & 0xFF); return; }
    if (cond == 14) { c.undefined(); return; }
    if (c.check_cond(cond)) {
        c.r[15] = c.get(15) + (u32)((s32)(s8)(op & 0xFF) * 2);
        c.cycles_ += 2;
        c.note_backward_branch(c.bus.cpu_pc, c.r[15]);
    }
}
void CPU::th_b_bl(CPU& c, u16 op) {
    switch ((op >> 11) & 3) {
        case 0:
            c.r[15] = c.get(15) + (u32)(((s32)((u32)(op & 0x7FF) << 21)) >> 20);
            c.cycles_ += 2;
            c.note_backward_branch(c.bus.cpu_pc, c.r[15]);
            return;
        case 2: c.r[14] = c.get(15) + (u32)(((s32)((u32)(op & 0x7FF) << 21)) >> 9); return;
        case 3: { u32 next = c.r[15]; c.r[15] = (c.r[14] + ((u32)(op & 0x7FF) << 1)) & ~1u; c.r[14] = next | 1; c.cycles_ += 2; return; }
        default: c.undefined(); return;
    }
}
void CPU::th_und(CPU& c, u16) { c.undefined(); }

void CPU::init_tables() {
    for (u32 idx = 0; idx < 4096; ++idx) {
        const u32 hi = idx >> 4;
        const u32 lo = idx & 0xFu;
        const u32 group = (hi >> 5) & 7u;
        ArmHandler h = &CPU::arm_und;
        switch (group) {
            case 0:
                if (hi == 0x12u && lo == 0x1u) h = &CPU::arm_bx;
                else if ((lo & 0x9u) == 0x9u) {
                    if ((lo & 0x6u) == 0) {
                        if ((hi & 0xFCu) == 0x00u) h = &CPU::arm_mul;
                        else if ((hi & 0xF8u) == 0x08u) h = &CPU::arm_mull;
                        else if ((hi & 0xFBu) == 0x10u) h = &CPU::arm_swp;
                        else h = &CPU::arm_und;
                    } else h = &CPU::arm_half;
                } else h = &CPU::arm_dp;
                break;
            case 1: h = &CPU::arm_dp; break;
            case 2: h = &CPU::arm_ldst; break;
            case 3: h = (lo & 1u) ? &CPU::arm_und : &CPU::arm_ldst; break;
            case 4: h = &CPU::arm_ldm; break;
            case 5: h = &CPU::arm_b; break;
            case 7: h = (hi & 0x10u) ? &CPU::arm_swi : &CPU::arm_und; break;
            default: h = &CPU::arm_und; break;
        }
        arm_lut_[idx] = h;
    }
    for (u32 idx = 0; idx < 1024; ++idx) {
        const u32 top3 = idx >> 7;
        ThumbHandler h = &CPU::th_und;
        switch (top3) {
            case 0: h = (((idx >> 5) & 3u) == 3u) ? &CPU::th_addsub : &CPU::th_shift; break;
            case 1: h = &CPU::th_imm8; break;
            case 2:
                if ((idx >> 4) == 0x10u) h = &CPU::th_alu;
                else if ((idx >> 4) == 0x11u) h = &CPU::th_hireg;
                else if ((idx >> 5) == 9u) h = &CPU::th_ldrpc;
                else h = &CPU::th_ldst_reg;
                break;
            case 3: h = &CPU::th_ldst_imm; break;
            case 4: h = &CPU::th_ldsth_sp; break;
            case 5: h = !(idx & 0x40u) ? &CPU::th_add_pcsp : &CPU::th_sp_pushpop; break;
            case 6: h = !(idx & 0x40u) ? &CPU::th_ldm : &CPU::th_bcond_swi; break;
            default: h = &CPU::th_b_bl; break;
        }
        thumb_lut_[idx] = h;
    }
    tables_init_ = true;
}

void CPU::exec_arm(u32 op) {
    arm_lut_[((op >> 16) & 0xFF0u) | ((op >> 4) & 0xFu)](*this, op);
}

void CPU::data_proc(u32 op) {
    const u32 opc = (op >> 21) & 15;
    const bool s = op & (1u << 20);
    const int rn = (op >> 16) & 15, rd = (op >> 12) & 15;
    if (!s && opc >= 8 && opc <= 11) { psr_transfer(op); return; }

    bool carry = flag_c(), regshift = false;
    u32 b;
    if (op & (1u << 25)) {
        u32 rot = ((op >> 8) & 15) * 2;
        b = ror32(op & 0xFF, rot);
        if (rot) carry = b >> 31;
    } else {
        int rm = op & 15;
        regshift = op & 0x10;
        u32 v = get(rm) + (regshift && rm == 15 ? 4 : 0);
        u32 amt = regshift ? (get((op >> 8) & 15) & 0xFF) : ((op >> 7) & 31);
        b = shift((op >> 5) & 3, v, amt, carry, !regshift);
    }
    const u32 a = get(rn) + (regshift && rn == 15 ? 4 : 0);
    const bool test = opc >= 8 && opc <= 11;
    u32 res = 0;
    bool logical = false;
    switch (opc) {
        case 0x0: res = a & b; logical = true; break;
        case 0x1: res = a ^ b; logical = true; break;
        case 0x2: res = alu_add(a, ~b, 1, s); break;
        case 0x3: res = alu_add(b, ~a, 1, s); break;
        case 0x4: res = alu_add(a, b, 0, s); break;
        case 0x5: res = alu_add(a, b, flag_c(), s); break;
        case 0x6: res = alu_add(a, ~b, flag_c(), s); break;
        case 0x7: res = alu_add(b, ~a, flag_c(), s); break;
        case 0x8: res = a & b; logical = true; break;
        case 0x9: res = a ^ b; logical = true; break;
        case 0xA: res = alu_add(a, ~b, 1, true); break;
        case 0xB: res = alu_add(a, b, 0, true); break;
        case 0xC: res = a | b; logical = true; break;
        case 0xD: res = b; logical = true; break;
        case 0xE: res = a & ~b; logical = true; break;
        default:  res = ~b; logical = true; break;
    }
    if (logical && s) { set_nz(res); set_c(carry); }
    if (test) return;
    if (rd == 15) {
        if (s) restore_spsr();
        set_pc(res);
        cycles_ += 2;
    } else r[rd] = res;
}

void CPU::psr_transfer(u32 op) {
    if (!(op & (1u << 21))) {                                // MRS
        r[(op >> 12) & 15] = (op & (1u << 22)) ? cur_spsr() : cpsr;
    } else {                                                  // MSR
        u32 val = (op & (1u << 25)) ? ror32(op & 0xFF, ((op >> 8) & 15) * 2) : get(op & 15);
        msr(op, val);
    }
}

void CPU::mul(u32 op) {
    int rd = (op >> 16) & 15, rn = (op >> 12) & 15, rs = (op >> 8) & 15, rm = op & 15;
    u32 res = get(rm) * get(rs);
    if (op & (1u << 21)) res += get(rn);
    r[rd] = res;
    if (op & (1u << 20)) set_nz(res);
    cycles_ += 2;
}

void CPU::mul_long(u32 op) {
    int rdhi = (op >> 16) & 15, rdlo = (op >> 12) & 15, rs = (op >> 8) & 15, rm = op & 15;
    u64 res = (op & (1u << 22)) ? (u64)((s64)(s32)get(rm) * (s64)(s32)get(rs))
                                : (u64)get(rm) * get(rs);
    if (op & (1u << 21)) res += ((u64)r[rdhi] << 32) | r[rdlo];
    r[rdlo] = (u32)res; r[rdhi] = (u32)(res >> 32);
    if (op & (1u << 20))
        cpsr = (cpsr & 0x3FFFFFFFu) | ((u32)(res >> 63) << 31) | (res == 0 ? 0x40000000u : 0);
    cycles_ += 3;
}

void CPU::swp(u32 op) {
    int rn = (op >> 16) & 15, rd = (op >> 12) & 15, rm = op & 15;
    u32 addr = get(rn);
    if (op & (1u << 22)) { u8 t = bus.read8(addr); bus.write8(addr, (u8)get(rm)); r[rd] = t; }
    else { u32 t = ror32(bus.read32(addr & ~3u), (addr & 3) * 8); bus.write32(addr & ~3u, get(rm)); r[rd] = t; }
    cycles_ += 3;
}

void CPU::halfword_transfer(u32 op) {
    bool p = op & (1u << 24), u = op & (1u << 23), imm = op & (1u << 22);
    bool w = op & (1u << 21), l = op & (1u << 20);
    int rn = (op >> 16) & 15, rd = (op >> 12) & 15, sh = (op >> 5) & 3;
    u32 off = imm ? (((op >> 4) & 0xF0) | (op & 0xF)) : get(op & 15);
    u32 base = get(rn), nb = u ? base + off : base - off, addr = p ? nb : base;
    if (l) {
        u32 v;
        if (sh == 1) v = ror32(bus.read16(addr & ~1u), (addr & 1) * 8);
        else if (sh == 2 || (addr & 1)) v = (u32)(s32)(s8)bus.read8(addr);
        else v = (u32)(s32)(s16)bus.read16(addr);
        if (w || !p) r[rn] = nb;
        if (rd == 15) set_pc(v); else r[rd] = v;
        cycles_ += 2;
    } else {
        bus.write16(addr, (u16)(get(rd) + (rd == 15 ? 4 : 0)));
        if (w || !p) r[rn] = nb;
        cycles_ += 1;
    }
}

void CPU::single_transfer(u32 op) {
    bool i = op & (1u << 25), p = op & (1u << 24), u = op & (1u << 23);
    bool b = op & (1u << 22), w = op & (1u << 21), l = op & (1u << 20);
    int rn = (op >> 16) & 15, rd = (op >> 12) & 15;
    u32 off;
    if (i) { bool c = flag_c(); off = shift((op >> 5) & 3, get(op & 15), (op >> 7) & 31, c, true); }
    else off = op & 0xFFF;
    u32 base = get(rn), nb = u ? base + off : base - off, addr = p ? nb : base;
    if (l) {
        u32 v = b ? bus.read8(addr) : ror32(bus.read32(addr & ~3u), (addr & 3) * 8);
        if (!p || w) r[rn] = nb;
        if (rd == 15) { set_pc(v); cycles_ += 2; } else r[rd] = v;
        cycles_ += 2;
    } else {
        u32 v = get(rd) + (rd == 15 ? 4 : 0);
        if (b) bus.write8(addr, (u8)v); else bus.write32(addr, v);
        if (!p || w) r[rn] = nb;
        cycles_ += 1;
    }
}

void CPU::block_transfer(u32 op) {
    bool p = op & (1u << 24), u = op & (1u << 23), s = op & (1u << 22);
    bool w = op & (1u << 21), l = op & (1u << 20);
    int rn = (op >> 16) & 15;
    u32 list = op & 0xFFFF;
    u32 base = r[rn];
    int count = popcnt(list);
    if (!list) { list = 0x8000; count = 16; }                // lista vazia: só r15, base += 0x40
    u32 nb = u ? base + 4 * count : base - 4 * count;
    u32 addr = u ? (p ? base + 4 : base) : (p ? nb : nb + 4);
    bool user_bank = s && !(l && (list & 0x8000));
    bool have_pc = false; u32 pcval = 0;
    for (int i = 0; i < 16; ++i) {
        if (!(list & (1u << i))) continue;
        if (l) {
            u32 v = bus.read32(addr & ~3u);
            if (i == 15) { have_pc = true; pcval = v; }
            else if (user_bank) user_reg(i) = v;
            else r[i] = v;
        } else {
            u32 v = i == 15 ? r[15] + 8 : (user_bank ? user_reg(i) : r[i]);
            bus.write32(addr & ~3u, v);
        }
        addr += 4;
        ++cycles_;
    }
    if (w && !(l && (list & (1u << rn)))) r[rn] = nb;
    if (have_pc) { if (s) restore_spsr(); set_pc(pcval); cycles_ += 2; }
}

// ============================================================================
//  THUMB (Tabela O(1) 1024 entradas via bits [15:6])
// ============================================================================
void CPU::exec_thumb(u16 op) {
    thumb_lut_[op >> 6](*this, op);
}

// ============================================================================
//  GBA (vídeo + cola)
// ============================================================================
GBA::GBA() : cpu(bus) {
    build_color_lut();
}

void GBA::build_color_lut() {
    for (int i = 0; i < 32768; ++i) {
        const u32 c = rgb555((u16)i);
        rgb555_lut_[i] = lcd_on_ ? lcd_adjust(c) : c;
    }
    bus.color_lut = rgb555_lut_.data();
    bus.refresh_pal32();
}

bool GBA::load_rom_file(const std::string& path) {
    std::vector<u8> d;
    return read_file(path, d) && bus.load_rom(std::move(d));
}
bool GBA::load_bios_file(const std::string& path) {
    std::vector<u8> d;
    return read_file(path, d) && bus.load_bios(d);
}

void GBA::reset() {
    bus.reset();
    cpu.reset(true);
    fb_.fill(0xFF000000u);
    apu_wr_ = apu_rd_ = 0;
    apu_cyc_acc_ = 0;
    apu_prev_l_ = apu_prev_r_ = apu_curr_l_ = apu_curr_r_ = 0.0f;
    apu_lp_l_ = apu_lp_r_ = 0.0f;
    apu_bq_z1_l_ = apu_bq_z2_l_ = 0.0f;
    apu_bq_z1_r_ = apu_bq_z2_r_ = 0.0f;
    resamp_pos_ = pull_pos_ = 0.0;
    pull_prev_l_ = pull_prev_r_ = 0;
    dc_in_l_ = dc_in_r_ = dc_out_l_ = dc_out_r_ = 0.0f;
    line_cycles_ = vcount_ = frame_cycles_ = 0;
    in_hblank_ = false;
}

int GBA::pull_audio(int16_t* stereo, int frames, int out_sample_rate) {
    if (!stereo || frames <= 0 || out_sample_rate <= 0) return 0;
    const double step = 32768.0 / (double)out_sample_rate;
    int produced = 0;
    while (produced < frames) {
        while (pull_pos_ >= 1.0) {
            if (((apu_wr_ - apu_rd_) & kApuRingMask) == 0) {
                return produced;
            }
            const u32 idx = (apu_rd_ & kApuRingMask) * 2u;
            pull_prev_l_ = apu_ring_[idx];
            pull_prev_r_ = apu_ring_[idx + 1];
            ++apu_rd_;
            pull_pos_ -= 1.0;
        }
        if (((apu_wr_ - apu_rd_) & kApuRingMask) == 0) {
            break;
        }
        const u32 nextIdx = (apu_rd_ & kApuRingMask) * 2u;
        const int16_t nL = apu_ring_[nextIdx];
        const int16_t nR = apu_ring_[nextIdx + 1];
        const float t = (float)pull_pos_;
        stereo[produced * 2] = (int16_t)((float)pull_prev_l_ + ((float)nL - (float)pull_prev_l_) * t);
        stereo[produced * 2 + 1] = (int16_t)((float)pull_prev_r_ + ((float)nR - (float)pull_prev_r_) * t);
        ++produced;
        pull_pos_ += step;
    }
    return produced;
}

void GBA::poll_color_mode() {
    const bool want = lcd_req_.load(std::memory_order_relaxed);
    if (want != lcd_on_) {
        lcd_on_ = want;
        build_color_lut();
    }
}

void GBA::run_frame(AudioEngine* audio, bool mute, float vol, int ffMul, bool skipRender) {
    poll_color_mode();
    constexpr int kFrame = kCyclesPerLine * kLinesPerFrame;
    const int sr = audio ? audio->sampleRate() : 48000;
    double resampStep = (32768.0 * (double)(ffMul > 0 ? ffMul : 1)) / (double)sr;
    if (audio && !mute) resampStep *= audio->rateCorrection();   // mantém o buffer de som no alvo (sem pulos nem estalos)
    const bool emitAudio = (audio && !mute);
    const bool dsInterp = (audio_filter_ != 2);

    while (frame_cycles_ < kFrame) {
        int c;
        if (cpu.idle_ || (bus.halted && !(bus.io[kIE >> 1] & bus.io[kIF >> 1] & 0x3FFF))) {
            // Parado (HALT) ou num laço ocioso: avança direto até o próximo evento do hardware.
            cpu.idle_ = false;
            int next_vid = (!in_hblank_ && line_cycles_ < 960) ? (960 - line_cycles_) : (kCyclesPerLine - line_cycles_);
            int limit = bus.next_timer_event(next_vid);
            int next_apu = std::max(4, 512 - apu_cyc_acc_);
            if (next_apu < limit) limit = next_apu;
            c = std::max(4, limit);
        } else {
            c = 0;
            do {
                c += cpu.step();
            } while (c < 24 && !bus.halted && !cpu.idle_);
        }
        // Valor do DAC DirectSound antes deste trecho: os estouros de timer acontecem dentro dele (no fim,
        // quando a CPU estava parada esperando o timer), então o valor antigo vale para os ciclos do trecho.
        // Com o filtro "Puro" fica o degrau exato do hardware; nos outros, a interpolação linear (sem chiado).
        const float dsPrevA = dsInterp ? bus.ds_interp_avg(0, c) : (float)bus.ds_a;
        const float dsPrevB = dsInterp ? bus.ds_interp_avg(1, c) : (float)bus.ds_b;
        if (bus.active_timers_mask) bus.tick_timers(c);
        advance_video(c, skipRender);
        frame_cycles_ += c;

        // APU 32768 Hz exata: 16777216 Hz / 512 ciclos = 32768 Hz
        int apuRem = c;
        while (apuRem > 0) {
            const int take = std::max(0, std::min(apuRem, 512 - apu_cyc_acc_));
            bus.ds_sum_a += dsPrevA * (float)take;
            bus.ds_sum_b += dsPrevB * (float)take;
            bus.ds_sum_cyc += take;
            apu_cyc_acc_ += take;
            apuRem -= take;
            if (apu_cyc_acc_ < 512) break;
            apu_cyc_acc_ -= 512;
            float sL = 0.0f, sR = 0.0f;
            bus.step_apu_32768(sL, sR);
            SNDLOG(++sndlog::apu; if (bus.ds_a) ++sndlog::nzA; if (bus.ds_b) ++sndlog::nzB);

            float fL = sL, fR = sR;
            if (audio_filter_ != 2) {
                // Butterworth 2ª ordem @ 32768 Hz: 0 = Nítido (~8.0 kHz), 1 = Suave (~4.5 kHz)
                const float b0 = (audio_filter_ == 1) ? 0.113755f : 0.282462f;
                const float b1 = (audio_filter_ == 1) ? 0.227510f : 0.564924f;
                const float b2 = b0;
                const float a1 = (audio_filter_ == 1) ? -0.846058f : -0.042038f;
                const float a2 = (audio_filter_ == 1) ? 0.301077f : 0.171886f;
                fL = b0 * sL + apu_bq_z1_l_;
                apu_bq_z1_l_ = b1 * sL - a1 * fL + apu_bq_z2_l_;
                apu_bq_z2_l_ = b2 * sL - a2 * fL;
                fR = b0 * sR + apu_bq_z1_r_;
                apu_bq_z1_r_ = b1 * sR - a1 * fR + apu_bq_z2_r_;
                apu_bq_z2_r_ = b2 * sR - a2 * fR;
            }
            apu_lp_l_ = fL;
            apu_lp_r_ = fR;

            apu_prev_l_ = apu_curr_l_;
            apu_prev_r_ = apu_curr_r_;
            apu_curr_l_ = fL;
            apu_curr_r_ = fR;

            if (((apu_wr_ - apu_rd_) & kApuRingMask) < (u32)(kApuRingSize - 2)) {
                const u32 idx = (apu_wr_ & kApuRingMask) * 2u;
                float cL = fL > 0.98f ? 0.98f : (fL < -0.98f ? -0.98f : fL);
                float cR = fR > 0.98f ? 0.98f : (fR < -0.98f ? -0.98f : fR);
                apu_ring_[idx] = (int16_t)(cL * 32767.0f);
                apu_ring_[idx + 1] = (int16_t)(cR * 32767.0f);
                ++apu_wr_;
            }

            if (emitAudio) {
                while (resamp_pos_ < 1.0) {
                    const float t = (float)resamp_pos_;
                    const float inL = (apu_prev_l_ + (apu_curr_l_ - apu_prev_l_) * t) * vol;
                    const float inR = (apu_prev_r_ + (apu_curr_r_ - apu_prev_r_) * t) * vol;
                    float l = inL - dc_in_l_ + 0.9985f * dc_out_l_;
                    float r = inR - dc_in_r_ + 0.9985f * dc_out_r_;
                    dc_in_l_ = inL; dc_out_l_ = l;
                    dc_in_r_ = inR; dc_out_r_ = r;
                    if (l > 0.98f) l = 0.98f; else if (l < -0.98f) l = -0.98f;
                    if (r > 0.98f) r = 0.98f; else if (r < -0.98f) r = -0.98f;
                    audio->pushSample(l, r);
                    resamp_pos_ += resampStep;
                }
                resamp_pos_ -= 1.0;
            }
        }
    }
    frame_cycles_ -= kFrame;
    if (!cheats_.empty()) apply_cheats();
#if !defined(__ANDROID__)
    if (sndlog::on()) {
        using namespace sndlog;
        const auto& io = bus.io;
        std::fprintf(f, "F%ld bios=%d cntL=%04X cntH=%04X cntX=%04X bias=%04X tm0=%04X/%04X tm1=%04X/%04X dma1=%04X>%08X dma2=%04X>%08X "
                        "fifoA+%ld fifoB+%ld cntA=%d cntB=%d ovf0=%ld ovf1=%ld dmaHit=%ld dmaMiss=%ld nzA=%ld nzB=%ld apu=%ld psg=%d%d%d%d IE=%04X IME=%d swi:",
                     frame, (int)bus.bios_loaded, io[0x80 >> 1], io[0x82 >> 1], io[0x84 >> 1], io[0x88 >> 1],
                     io[0x100 >> 1], io[0x102 >> 1], io[0x104 >> 1], io[0x106 >> 1],
                     io[0xC6 >> 1], bus.dma_dst(1), io[0xD2 >> 1], bus.dma_dst(2),
                     fifoA, fifoB, (int)bus.fifo_a_cnt, (int)bus.fifo_b_cnt, ovf0, ovf1, dmaHit, dmaMiss, nzA, nzB, apu,
                     (int)bus.psg[0].on, (int)bus.psg[1].on, (int)bus.psg[2].on, (int)bus.psg[3].on,
                     io[kIE >> 1], (int)(io[kIME >> 1] & 1));
        for (int k = 0; k < 256; ++k) if (swi[k]) { std::fprintf(f, " %02X*%ld", k, swi[k]); swi[k] = 0; }
        std::fputc('\n', f);
        if ((frame & 63) == 0) std::fflush(f);
        fifoA = fifoB = ovf0 = ovf1 = dmaHit = dmaMiss = nzA = nzB = apu = 0;
        ++frame;
        if (frame == 7200) { std::fclose(f); f = nullptr; }
    }
#endif
}

void GBA::advance_video(int cycles, bool skipRender) {
    u16& dispstat = bus.io[kDISPSTAT >> 1];
    while (cycles > 0) {
        int next_evt = !in_hblank_ ? (960 - line_cycles_) : (kCyclesPerLine - line_cycles_);
        int step = (cycles < next_evt) ? cycles : next_evt;
        if (step <= 0) step = 1;
        line_cycles_ += step;
        cycles -= step;
        if (!in_hblank_ && line_cycles_ >= 960) {
            in_hblank_ = true;
            dispstat |= 2;
            if (dispstat & 0x10) bus.request_irq(Irq::HBlank);
            if (vcount_ < kScreenH) {
                if (!skipRender) render_scanline(vcount_);
                bus.trigger_dma(2);
            }
        }
        if (line_cycles_ >= kCyclesPerLine) {
            line_cycles_ -= kCyclesPerLine;
            in_hblank_ = false;
            dispstat &= (u16)~2;
            vcount_ = (vcount_ + 1) % kLinesPerFrame;
            bus.io[kVCOUNT >> 1] = (u16)vcount_;
            if (vcount_ == 160) {
                dispstat |= 1;
                if (dispstat & 0x08) bus.request_irq(Irq::VBlank);
                bus.trigger_dma(1);
            } else if (vcount_ == 227) {
                dispstat &= (u16)~1;
            } else if (vcount_ == 0) {
                u32 r2x = bus.io[0x28 >> 1] | ((u32)bus.io[0x2A >> 1] << 16);
                u32 r2y = bus.io[0x2C >> 1] | ((u32)bus.io[0x2E >> 1] << 16);
                u32 r3x = bus.io[0x38 >> 1] | ((u32)bus.io[0x3A >> 1] << 16);
                u32 r3y = bus.io[0x3C >> 1] | ((u32)bus.io[0x3E >> 1] << 16);
                bus.bg2_ref_x = ((s32)(r2x << 4)) >> 4; bus.bg2_ref_y = ((s32)(r2y << 4)) >> 4;
                bus.bg3_ref_x = ((s32)(r3x << 4)) >> 4; bus.bg3_ref_y = ((s32)(r3y << 4)) >> 4;
            }
            if ((dispstat >> 8) == vcount_) {
                dispstat |= 4;
                if (dispstat & 0x20) bus.request_irq(Irq::VCount);
            } else dispstat &= (u16)~4;
        }
    }
}

static inline void plot_pixel(int x, u32 col, u8 rank, u8 lbit, u8 semi,
                              u32* out, u8* prio, u8* layer, u8* obj_semi,
                              u32* under_col, u8* under_prio, u8* under_layer) {
    if (rank < prio[x]) {
        under_col[x] = out[x];
        under_prio[x] = prio[x];
        under_layer[x] = layer[x];
        out[x] = col;
        prio[x] = rank;
        layer[x] = lbit;
        if (obj_semi) obj_semi[x] = semi;
    } else if (rank < under_prio[x]) {
        under_col[x] = col;
        under_prio[x] = rank;
        under_layer[x] = lbit;
    }
}

void GBA::draw_text_bg(int bg, int y, u32* out, u8* prio, u8* layer, u32* under_col, u8* under_prio, u8* under_layer, u8 bg_prio, const u8* win_mask) {
    const u16 cnt = bus.io[(0x08 >> 1) + bg];
    const u16 mos = (cnt & 0x40) ? bus.io[0x4C >> 1] : 0;
    const int mos_h = (mos & 0xF) + 1;
    const int mos_v = ((mos >> 4) & 0xF) + 1;
    const int eff_y = (mos_v > 1) ? (y - (y % mos_v)) : y;
    const u32 charbase = ((cnt >> 2) & 3) * 0x4000, scrbase = ((cnt >> 8) & 31) * 0x800;
    const bool bpp8 = (cnt & 0x80) != 0;
    const int size = cnt >> 14;
    const u32 hofs = bus.io[(0x10 >> 1) + bg * 2] & 0x1FF, vofs = bus.io[(0x12 >> 1) + bg * 2] & 0x1FF;
    const u32 w = (size & 1) ? 512 : 256, h = (size & 2) ? 512 : 256;
    const u32 sy = ((u32)eff_y + vofs) & (h - 1);
    const u32 ty = sy >> 3, py0 = sy & 7;
    const u32 yblk = (size >= 2) ? ((ty >> 5) << (size == 3 ? 1 : 0)) : 0;
    const u32 rowBase = scrbase + yblk * 0x800 + (ty & 31) * 64;
    const u8 lbit = (u8)(1u << bg);
    const u8 rank = (u8)((bg_prio << 3) | (1 + bg));
    const u8* vram = bus.vram.data();
    const u32 wideMask = (size & 1) ? 1 : 0;

    if (mos_h > 1) {
        u32 last_col = 0; bool last_valid = false;
        for (int mx = 0; mx < kScreenW; ++mx) {
            if ((mx % mos_h) == 0) {
                last_valid = false;
                const u32 sx = ((u32)mx + hofs) & (w - 1);
                const u32 tx = sx >> 3, fx = sx & 7;
                const u32 eoff = rowBase + (wideMask ? (tx >> 5) * 0x800 : 0) + (tx & 31) * 2;
                if (eoff + 1 < 0x18000) {
                    const u16 e = rd<u16>(&vram[eoff]);
                    const u32 tile = e & 0x3FF;
                    const u32 px = (e & 0x400) ? (7 - fx) : fx;
                    const u32 py = (e & 0x800) ? (7 - py0) : py0;
                    if (bpp8) {
                        const u32 a = charbase + tile * 64 + py * 8 + px;
                        if (a < 0x18000 && vram[a]) { last_col = bus.pal32[vram[a]]; last_valid = true; }
                    } else {
                        const u32 a = charbase + tile * 32 + py * 4 + (px >> 1);
                        if (a < 0x18000) {
                            const u32 idx = (vram[a] >> ((px & 1) * 4)) & 15u;
                            if (idx) { last_col = bus.pal32[(u32)(e >> 12) * 16 + idx]; last_valid = true; }
                        }
                    }
                }
            }
            if (last_valid && (win_mask[mx] & lbit) && under_prio[mx] > rank) {
                plot_pixel(mx, last_col, rank, lbit, 0, out, prio, layer, nullptr, under_col, under_prio, under_layer);
            }
        }
        return;
    }

    int x = 0;
    while (x < kScreenW) {
        const u32 sx = ((u32)x + hofs) & (w - 1);
        const u32 tx = sx >> 3;
        const u32 fx0 = sx & 7;
        const int span = std::min<int>(8 - (int)fx0, kScreenW - x);
        const u32 eoff = rowBase + (wideMask ? (tx >> 5) * 0x800 : 0) + (tx & 31) * 2;
        if (eoff + 1 >= 0x18000) { x += span; continue; }
        const u16 e = rd<u16>(&vram[eoff]);
        const u32 tile = e & 0x3FF;
        const bool hflip = (e & 0x400) != 0;
        const u32 py = (e & 0x800) ? (7 - py0) : py0;
        // A linha do tile é lida de uma vez (8 ou 4 bytes) e, com espelho, já invertida: no laço cada
        // ponto é só "pega os bits de baixo e desloca", sem calcular endereço por pixel.
        if (bpp8) {
            const u32 rowAddr = charbase + tile * 64 + py * 8;
            if (rowAddr + 8 <= 0x18000) {
                u64 bits = rd<u64>(&vram[rowAddr]);
                if (bits == 0) { x += span; continue; }
                if (hflip) bits = __builtin_bswap64(bits);
                bits >>= fx0 * 8;
                for (int k = 0; k < span; ++k, ++x, bits >>= 8) {
                    const u32 idx = (u32)(bits & 0xFFu);
                    if (!idx || !(win_mask[x] & lbit) || under_prio[x] <= rank) continue;
                    plot_pixel(x, bus.pal32[idx], rank, lbit, 0,
                               out, prio, layer, nullptr, under_col, under_prio, under_layer);
                }
            } else {
                x += span;
            }
        } else {
            const u32 rowAddr = charbase + tile * 32 + py * 4;
            if (rowAddr + 4 <= 0x18000) {
                u32 bits = rd<u32>(&vram[rowAddr]);
                if (bits == 0) { x += span; continue; }
                if (hflip) {
                    bits = __builtin_bswap32(bits);
                    bits = ((bits & 0x0F0F0F0Fu) << 4) | ((bits >> 4) & 0x0F0F0F0Fu);
                }
                bits >>= fx0 * 4;
                const u32* palBank = &bus.pal32[(u32)(e >> 12) * 16];
                for (int k = 0; k < span; ++k, ++x, bits >>= 4) {
                    const u32 idx = bits & 15u;
                    if (!idx || !(win_mask[x] & lbit) || under_prio[x] <= rank) continue;
                    plot_pixel(x, palBank[idx], rank, lbit, 0,
                               out, prio, layer, nullptr, under_col, under_prio, under_layer);
                }
            } else {
                x += span;
            }
        }
    }
}

void GBA::draw_affine_bg(int bg, int y, u32* out, u8* prio, u8* layer, u32* under_col, u8* under_prio, u8* under_layer, u8 bg_prio, const u8* win_mask) {
    (void)y;
    const u16 cnt = bus.io[(0x08 >> 1) + bg];
    const int mos_h = (cnt & 0x40) ? ((bus.io[0x4C >> 1] & 0xF) + 1) : 1;
    const u32 charbase = ((cnt >> 2) & 3) * 0x4000, scrbase = ((cnt >> 8) & 31) * 0x800;
    const int dim = 128 << (cnt >> 14);
    const int tpr = dim >> 3;
    const bool wrap = (cnt & 0x2000) != 0;
    const u32 base = (bg == 2 ? 0x20 : 0x30) >> 1;
    const u8 lbit = (u8)(1u << bg);
    const u8 rank = (u8)((bg_prio << 3) | (1 + bg));
    s16 pa = (s16)bus.io[base + 0], pb = (s16)bus.io[base + 1];
    s16 pc = (s16)bus.io[base + 2], pd = (s16)bus.io[base + 3];
    s32 rx = (bg == 2) ? bus.bg2_ref_x : bus.bg3_ref_x;
    s32 ry = (bg == 2) ? bus.bg2_ref_y : bus.bg3_ref_y;
    u32 last_col = 0; bool last_valid = false;
    for (int x = 0; x < kScreenW; ++x) {
        if (mos_h == 1 || (x % mos_h) == 0) {
            last_valid = false;
            int px = rx >> 8, py = ry >> 8;
            if (wrap) { px &= (dim - 1); py &= (dim - 1); }
            if (px >= 0 && py >= 0 && px < dim && py < dim) {
                u8 tile = bus.vram[(scrbase + (py >> 3) * tpr + (px >> 3)) & 0xFFFFu];
                u8 cidx = bus.vram[(charbase + tile * 64 + (py & 7) * 8 + (px & 7)) & 0xFFFFu];
                if (cidx) { last_col = bus.pal32[cidx]; last_valid = true; }
            }
        }
        if (last_valid && (win_mask[x] & lbit) && under_prio[x] > rank) {
            plot_pixel(x, last_col, rank, lbit, 0, out, prio, layer, nullptr, under_col, under_prio, under_layer);
        }
        rx += pa; ry += pc;
    }
    if (bg == 2) { bus.bg2_ref_x += pb; bus.bg2_ref_y += pd; }
    else { bus.bg3_ref_x += pb; bus.bg3_ref_y += pd; }
}

void GBA::draw_sprites(int y, u32* out, u8* prio, u8* obj_semi, u8* obj_win, u8* obj_has, const u8* win_mask, bool check_win) {
    const u16 dc = bus.io[kDISPCNT >> 1];
    const u16 mos_reg = bus.io[0x4C >> 1];
    const int obj_mos_h = ((mos_reg >> 8) & 0xF) + 1;
    const int obj_mos_v = ((mos_reg >> 12) & 0xF) + 1;
    const bool map1d = (dc & 0x40) != 0;
    const u32 min_addr = ((dc & 7) >= 3) ? 0x14000u : 0x10000u;
    const bool win_pass = (out == nullptr);
    static constexpr int kW[4][4] = {{8,16,32,64},{16,32,32,64},{8,8,16,32},{8,8,8,8}};
    static constexpr int kH[4][4] = {{8,16,32,64},{8,8,16,32},{16,32,32,64},{8,8,8,8}};
    for (int i = 127; i >= 0; --i) {
        const u16 a0 = rd<u16>(&bus.oam[i * 8 + 0]);
        const u8 mode = (u8)((a0 >> 10) & 3);
        if (mode == 3) continue;
        if (win_pass ? (mode != 2) : (mode == 2)) continue;
        const bool aff = (a0 & 0x100) != 0, dbl = (a0 & 0x200) != 0;
        if (!aff && dbl) continue;
        const u16 a1 = rd<u16>(&bus.oam[i * 8 + 2]);
        const int shape = (a0 >> 14) & 3, sz = (a1 >> 14) & 3;
        const int w = kW[shape][sz], h = kH[shape][sz];
        const int bw = (aff && dbl) ? w * 2 : w, bh = (aff && dbl) ? h * 2 : h;
        int sy = a0 & 0xFF; if (sy >= 160) sy -= 256;
        if (y < sy || y >= sy + bh) continue;
        int sx = a1 & 0x1FF; if (sx >= 256) sx -= 512;
        const int lx0 = std::max(0, -sx), lx1 = std::min(bw, kScreenW - sx);
        if (lx0 >= lx1) continue;

        const u16 a2 = rd<u16>(&bus.oam[i * 8 + 4]);
        const u8 sprio = (u8)((a2 >> 10) & 3);
        const bool bpp8 = (a0 & 0x2000) != 0;
        const u32 tnum = a2 & 0x3FF, pbank = (a2 >> 12) & 15;
        s16 pa = 0x100, pb = 0, pc = 0, pd = 0x100;
        if (aff) {
            int p = (a1 >> 9) & 31;
            pa = (s16)rd<u16>(&bus.oam[p * 32 + 6]); pb = (s16)rd<u16>(&bus.oam[p * 32 + 14]);
            pc = (s16)rd<u16>(&bus.oam[p * 32 + 22]); pd = (s16)rd<u16>(&bus.oam[p * 32 + 30]);
        }
        const bool obj_mos = (a0 & 0x1000) != 0;
        const int mos_y = (obj_mos && obj_mos_v > 1) ? std::max(sy, std::min(sy + bh - 1, y - (y % obj_mos_v))) : y;
        const int ly = mos_y - sy;
        const bool hf = !aff && (a1 & 0x1000), vf = !aff && (a1 & 0x2000);
        const u32* palBank = bpp8 ? &bus.pal32[256] : &bus.pal32[256 + pbank * 16];
        const int ty_nonaff = vf ? (h - 1 - ly) : ly;
        const u32 tile_row_base = map1d ? (u32)(ty_nonaff >> 3) * (u32)(w >> 3) : (u32)(ty_nonaff >> 3) * 32u;
        const u32 tbase_clean = tnum & ~(bpp8 ? 1u : 0u);
        const u32 bpp_mul = bpp8 ? 2u : 1u;

        for (int lx = lx0; lx < lx1; ++lx) {
            const int x = sx + lx;
            if (!win_pass && check_win && !(win_mask[x] & 0x10)) continue;
            const int eff_lx = (obj_mos && obj_mos_h > 1) ? std::max(lx0, std::min(lx1 - 1, (x - (x % obj_mos_h)) - sx)) : lx;
            int tx, ty;
            if (aff) {
                tx = ((pa * (eff_lx - (bw >> 1)) + pb * (ly - (bh >> 1))) >> 8) + (w >> 1);
                ty = ((pc * (eff_lx - (bw >> 1)) + pd * (ly - (bh >> 1))) >> 8) + (h >> 1);
                if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
            } else {
                tx = hf ? (w - 1 - eff_lx) : eff_lx;
                ty = ty_nonaff;
            }
            const u32 toff = aff
                ? (map1d
                    ? (tnum + (u32)((ty >> 3) * (w >> 3) + (tx >> 3)) * bpp_mul)
                    : (tbase_clean + (u32)((ty >> 3) * 32 + (tx >> 3) * (int)bpp_mul)))
                : (map1d
                    ? (tnum + (tile_row_base + (u32)(tx >> 3)) * bpp_mul)
                    : (tbase_clean + tile_row_base + (u32)(tx >> 3) * bpp_mul));
            const u32 addr = 0x10000u + ((toff & 0x3FFu) * 32u);
            if (addr < min_addr) continue;
            u8 cidx = 0;
            if (bpp8) {
                const u32 pa8 = addr + (u32)((ty & 7) * 8 + (tx & 7));
                if (pa8 < 0x18000u) cidx = bus.vram[pa8];
            } else {
                const u32 pa4 = addr + (u32)((ty & 7) * 4 + ((tx & 7) >> 1));
                if (pa4 < 0x18000u) {
                    const u8 b = bus.vram[pa4];
                    cidx = (tx & 1) ? (b >> 4) : (b & 15);
                }
            }
            if (cidx) {
                if (win_pass) { obj_win[x] = 1; continue; }
                out[x] = palBank[cidx];
                prio[x] = sprio;
                obj_has[x] = 1;
                obj_semi[x] = (mode == 1) ? 1 : 0;
            }
        }
    }
}

void GBA::render_scanline(int y) {
    u32* out = &fb_[y * kScreenW];
    const u16 dc = bus.io[kDISPCNT >> 1];
    const u32 backdrop = bus.pal32[0];
    if (dc & 0x80) { for (int x = 0; x < kScreenW; ++x) out[x] = 0xFFFFFFFFu; return; }  // forced blank

    std::array<u8, kScreenW> prio, layer, bg_under_prio, bg_under_layer, obj_semi{}, obj_win{}, win_mask;
    std::array<u32, kScreenW> bg_under;
    prio.fill(0xFF);
    layer.fill(0x20); // bit 5 = backdrop
    bg_under_prio.fill(0xFF);
    bg_under_layer.fill(0x20);
    bg_under.fill(backdrop);

    const bool any_win = (dc & 0xE000u) != 0;
    if (!any_win) {
        win_mask.fill(0x3F);
    } else {
        const u8 winout = (u8)(bus.io[0x4A >> 1] & 0x3F);
        const u8 winobj = (u8)((bus.io[0x4A >> 1] >> 8) & 0x3F);
        const u8 win0in = (u8)(bus.io[0x48 >> 1] & 0x3F);
        const u8 win1in = (u8)((bus.io[0x48 >> 1] >> 8) & 0x3F);
        if ((dc & 0x8000u) && (dc & 0x1000u)) {
            draw_sprites(y, nullptr, nullptr, nullptr, obj_win.data(), nullptr, nullptr, false);
        }
        auto in_win = [&](int widx) -> bool {
            u16 v = bus.io[(0x44 + widx * 2) >> 1];
            int y1 = v >> 8, y2 = v & 0xFF;
            if (y1 <= y2) return y >= y1 && y < y2;
            return y >= y1 || y < y2;
        };
        const bool w0v = (dc & 0x2000u) && in_win(0);
        const bool w1v = (dc & 0x4000u) && in_win(1);
        const int w0x1 = bus.io[0x40 >> 1] >> 8, w0x2 = bus.io[0x40 >> 1] & 0xFF;
        const int w1x1 = bus.io[0x42 >> 1] >> 8, w1x2 = bus.io[0x42 >> 1] & 0xFF;
        for (int x = 0; x < kScreenW; ++x) {
            if (w0v && (w0x1 <= w0x2 ? (x >= w0x1 && x < w0x2) : (x >= w0x1 || x < w0x2))) win_mask[x] = win0in;
            else if (w1v && (w1x1 <= w1x2 ? (x >= w1x1 && x < w1x2) : (x >= w1x1 || x < w1x2))) win_mask[x] = win1in;
            else if ((dc & 0x8000u) && obj_win[x]) win_mask[x] = winobj;
            else win_mask[x] = winout;
        }
    }

    const u32 frame = (dc & 0x10) ? 0xA000 : 0;
    for (int x = 0; x < kScreenW; ++x) out[x] = backdrop;
    const u8 bg2_rank = (u8)(((bus.io[(0x08 >> 1) + 2] & 3) << 3) | 3);
    switch (dc & 7) {
        case 0:
            for (int bg = 0; bg < 4; ++bg)
                if (dc & (0x100 << bg))
                    draw_text_bg(bg, y, out, prio.data(), layer.data(), bg_under.data(), bg_under_prio.data(), bg_under_layer.data(), (u8)(bus.io[(0x08 >> 1) + bg] & 3), win_mask.data());
            break;
        case 1:
            for (int bg = 0; bg < 2; ++bg)
                if (dc & (0x100 << bg))
                    draw_text_bg(bg, y, out, prio.data(), layer.data(), bg_under.data(), bg_under_prio.data(), bg_under_layer.data(), (u8)(bus.io[(0x08 >> 1) + bg] & 3), win_mask.data());
            if (dc & 0x400) draw_affine_bg(2, y, out, prio.data(), layer.data(), bg_under.data(), bg_under_prio.data(), bg_under_layer.data(), (u8)(bus.io[(0x08 >> 1) + 2] & 3), win_mask.data());
            break;
        case 2:
            if (dc & 0x400) draw_affine_bg(2, y, out, prio.data(), layer.data(), bg_under.data(), bg_under_prio.data(), bg_under_layer.data(), (u8)(bus.io[(0x08 >> 1) + 2] & 3), win_mask.data());
            if (dc & 0x800) draw_affine_bg(3, y, out, prio.data(), layer.data(), bg_under.data(), bg_under_prio.data(), bg_under_layer.data(), (u8)(bus.io[(0x08 >> 1) + 3] & 3), win_mask.data());
            break;
        case 3:
            if (dc & 0x400) for (int x = 0; x < kScreenW; ++x) if (win_mask[x] & 4)
                plot_pixel(x, rgb555_lut_[rd<u16>(&bus.vram[(y * 240 + x) * 2]) & 0x7FFFu], bg2_rank, 4, 0, out, prio.data(), layer.data(), nullptr, bg_under.data(), bg_under_prio.data(), bg_under_layer.data());
            break;
        case 4:
            if (dc & 0x400) for (int x = 0; x < kScreenW; ++x) if (win_mask[x] & 4) {
                u8 idx = bus.vram[frame + y * 240 + x];
                if (idx) plot_pixel(x, bus.pal32[idx], bg2_rank, 4, 0, out, prio.data(), layer.data(), nullptr, bg_under.data(), bg_under_prio.data(), bg_under_layer.data());
            }
            break;
        case 5:
            if (dc & 0x400) for (int x = 0; x < kScreenW; ++x) if ((win_mask[x] & 4) && x < 160 && y < 128)
                plot_pixel(x, rgb555_lut_[rd<u16>(&bus.vram[frame + (y * 160 + x) * 2]) & 0x7FFFu], bg2_rank, 4, 0, out, prio.data(), layer.data(), nullptr, bg_under.data(), bg_under_prio.data(), bg_under_layer.data());
            break;
        default: break;
    }

    bool any_semi = false;
    if (dc & 0x1000) {
        std::array<u32, kScreenW> obj_col{};
        std::array<u8, kScreenW> obj_prio{}, obj_semi_buf{}, obj_has{};
        draw_sprites(y, obj_col.data(), obj_prio.data(), obj_semi_buf.data(), obj_win.data(), obj_has.data(), win_mask.data(), any_win);
        for (int x = 0; x < kScreenW; ++x) {
            if (!obj_has[x]) continue;
            if (obj_semi_buf[x]) any_semi = true;
            plot_pixel(x, obj_col[x], (u8)(obj_prio[x] << 3), 0x10, obj_semi_buf[x],
                       out, prio.data(), layer.data(), obj_semi.data(),
                       bg_under.data(), bg_under_prio.data(), bg_under_layer.data());
        }
    }

    const u16 bldcnt = bus.io[0x50 >> 1];
    const u8 bmode = (u8)((bldcnt >> 6) & 3);
    if (bmode != 0 || any_semi) {
        const u16 bldalpha = bus.io[0x52 >> 1];
        const int eva = std::min(16, (int)(bldalpha & 0x1F));
        const int evb = std::min(16, (int)((bldalpha >> 8) & 0x1F));
        const int evy = std::min(16, (int)(bus.io[0x54 >> 1] & 0x1F));
        const u8 target2 = (u8)(bldcnt >> 8);
        for (int x = 0; x < kScreenW; ++x) {
            const bool semi = obj_semi[x] != 0;
            const bool is1st = (bldcnt & layer[x]) != 0;
            const bool is2nd = (target2 & bg_under_layer[x]) != 0;
            const bool allow_fx = (win_mask[x] & 0x20) != 0;
            u8 eff = 0;
            if (semi && is2nd) eff = 1;
            else if (allow_fx && is1st) eff = (bmode == 1 && !is2nd) ? 0 : bmode;
            if (eff == 0) continue;
            const u32 c1 = out[x];
            const u32 r1 = c1 & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = (c1 >> 16) & 0xFF;
            if (eff == 1) {
                const u32 c2 = bg_under[x];
                const u32 r2 = c2 & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = (c2 >> 16) & 0xFF;
                const u32 r = std::min(255u, (r1 * eva + r2 * evb) >> 4);
                const u32 g = std::min(255u, (g1 * eva + g2 * evb) >> 4);
                const u32 b = std::min(255u, (b1 * eva + b2 * evb) >> 4);
                out[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
            } else if (eff == 2) {
                const u32 r = r1 + (((255u - r1) * evy) >> 4);
                const u32 g = g1 + (((255u - g1) * evy) >> 4);
                const u32 b = b1 + (((255u - b1) * evy) >> 4);
                out[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
            } else {
                const u32 r = r1 - ((r1 * evy) >> 4);
                const u32 g = g1 - ((g1 * evy) >> 4);
                const u32 b = b1 - ((b1 * evy) >> 4);
                out[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
            }
        }
    }
}

namespace {
template <class T> void st_put(std::vector<u8>& out, const T& v) {
    const u8* p = reinterpret_cast<const u8*>(&v);
    out.insert(out.end(), p, p + sizeof(T));
}
template <class T> bool st_get(const u8* data, size_t len, size_t& pos, T& v) {
    if (pos + sizeof(T) > len) return false;
    std::memcpy(&v, data + pos, sizeof(T));
    pos += sizeof(T);
    return true;
}
void st_put_bytes(std::vector<u8>& out, const u8* p, size_t n) {
    u32 sz = (u32)n;
    st_put(out, sz);
    if (n) out.insert(out.end(), p, p + n);
}
bool st_get_vec(const u8* data, size_t len, size_t& pos, std::vector<u8>& dst) {
    u32 sz = 0;
    if (!st_get(data, len, pos, sz) || pos + sz > len) return false;
    dst.assign(data + pos, data + pos + sz);
    pos += sz;
    return true;
}
} // namespace

bool Bus::serialize(std::vector<u8>& out) const {
    st_put(out, ewram); st_put(out, iwram); st_put(out, pal); st_put(out, vram); st_put(out, oam);
    st_put(out, sram); st_put(out, io);
    st_put_bytes(out, flash.data(), flash.size());
    st_put_bytes(out, eeprom_.data(), eeprom_.size());
    st_put(out, save_kind); st_put(out, flash_state); st_put(out, flash_bank); st_put(out, flash_id);
    st_put(out, bg2_ref_x); st_put(out, bg2_ref_y); st_put(out, bg3_ref_x); st_put(out, bg3_ref_y);
    st_put(out, fifo_a); st_put(out, fifo_b);
    st_put(out, fifo_a_rd); st_put(out, fifo_a_wr); st_put(out, fifo_a_cnt);
    st_put(out, fifo_b_rd); st_put(out, fifo_b_wr); st_put(out, fifo_b_cnt);
    st_put(out, ds_a); st_put(out, ds_b); st_put(out, wave_ram); st_put(out, psg);
    st_put(out, frame_seq_acc); st_put(out, frame_seq_step); st_put(out, active_timers_mask);
    st_put(out, timers_); st_put(out, dma_);
    st_put(out, eeprom_state_); st_put(out, eeprom_addr_); st_put(out, eeprom_bits_); st_put(out, eeprom_shift_);
    st_put(out, eeprom_is_14bit_); st_put(out, has_eeprom_);
    st_put(out, halted); st_put(out, has_rtc); st_put(out, last_bios_op); st_put(out, cpu_pc);
    st_put(out, gpio_data_); st_put(out, gpio_dir_); st_put(out, gpio_ctrl_);
    st_put(out, rtc_ctrl_); st_put(out, rtc_state_); st_put(out, rtc_cmd_); st_put(out, rtc_bit_);
    st_put(out, rtc_byte_idx_); st_put(out, rtc_prev_clk_); st_put(out, rtc_prev_cs_); st_put(out, rtc_bytes_);
    return true;
}

bool Bus::deserialize(const u8* data, size_t len, size_t& pos) {
    if (!st_get(data, len, pos, ewram) || !st_get(data, len, pos, iwram) ||
        !st_get(data, len, pos, pal) || !st_get(data, len, pos, vram) || !st_get(data, len, pos, oam) ||
        !st_get(data, len, pos, sram) || !st_get(data, len, pos, io) ||
        !st_get_vec(data, len, pos, flash) || !st_get_vec(data, len, pos, eeprom_)) return false;
    if (!st_get(data, len, pos, save_kind) || !st_get(data, len, pos, flash_state) ||
        !st_get(data, len, pos, flash_bank) || !st_get(data, len, pos, flash_id) ||
        !st_get(data, len, pos, bg2_ref_x) || !st_get(data, len, pos, bg2_ref_y) ||
        !st_get(data, len, pos, bg3_ref_x) || !st_get(data, len, pos, bg3_ref_y) ||
        !st_get(data, len, pos, fifo_a) || !st_get(data, len, pos, fifo_b) ||
        !st_get(data, len, pos, fifo_a_rd) || !st_get(data, len, pos, fifo_a_wr) || !st_get(data, len, pos, fifo_a_cnt) ||
        !st_get(data, len, pos, fifo_b_rd) || !st_get(data, len, pos, fifo_b_wr) || !st_get(data, len, pos, fifo_b_cnt) ||
        !st_get(data, len, pos, ds_a) || !st_get(data, len, pos, ds_b) ||
        !st_get(data, len, pos, wave_ram) || !st_get(data, len, pos, psg) ||
        !st_get(data, len, pos, frame_seq_acc) || !st_get(data, len, pos, frame_seq_step) ||
        !st_get(data, len, pos, active_timers_mask) || !st_get(data, len, pos, timers_) || !st_get(data, len, pos, dma_) ||
        !st_get(data, len, pos, eeprom_state_) || !st_get(data, len, pos, eeprom_addr_) ||
        !st_get(data, len, pos, eeprom_bits_) || !st_get(data, len, pos, eeprom_shift_) ||
        !st_get(data, len, pos, eeprom_is_14bit_) || !st_get(data, len, pos, has_eeprom_) ||
        !st_get(data, len, pos, halted) || !st_get(data, len, pos, has_rtc) ||
        !st_get(data, len, pos, last_bios_op) || !st_get(data, len, pos, cpu_pc) ||
        !st_get(data, len, pos, gpio_data_) || !st_get(data, len, pos, gpio_dir_) || !st_get(data, len, pos, gpio_ctrl_) ||
        !st_get(data, len, pos, rtc_ctrl_) || !st_get(data, len, pos, rtc_state_) ||
        !st_get(data, len, pos, rtc_cmd_) || !st_get(data, len, pos, rtc_bit_) ||
        !st_get(data, len, pos, rtc_byte_idx_) || !st_get(data, len, pos, rtc_prev_clk_) ||
        !st_get(data, len, pos, rtc_prev_cs_) || !st_get(data, len, pos, rtc_bytes_)) return false;
    refresh_pal32();
    // Não marca o save como alterado: carregar um estado (ou voltar no tempo) não pode sobrescrever
    // o arquivo de save do jogo. Ele só é gravado de novo quando o jogo salvar de verdade.
    return true;
}

bool CPU::serialize(std::vector<u8>& out) const {
    st_put(out, r); st_put(out, cpsr);
    st_put(out, bank_sp_); st_put(out, bank_lr_); st_put(out, spsr_);
    st_put(out, fiq_hi_); st_put(out, usr_hi_);
    st_put(out, wait_mask_); st_put(out, wait_pc_); st_put(out, cycles_);
    return true;
}

bool CPU::deserialize(const u8* data, size_t len, size_t& pos) {
    return st_get(data, len, pos, r) && st_get(data, len, pos, cpsr) &&
           st_get(data, len, pos, bank_sp_) && st_get(data, len, pos, bank_lr_) && st_get(data, len, pos, spsr_) &&
           st_get(data, len, pos, fiq_hi_) && st_get(data, len, pos, usr_hi_) &&
           st_get(data, len, pos, wait_mask_) && st_get(data, len, pos, wait_pc_) && st_get(data, len, pos, cycles_);
}

std::vector<u8> GBA::save_state() const {
    std::vector<u8> out;
    out.reserve(0x80000);
    save_state_into(out);
    return out;
}

void GBA::save_state_into(std::vector<u8>& out) const {
    out.clear();   // reaproveita a memória já reservada (rewind não aloca durante o jogo)
    const u32 magic = 0x41424741u; // "AGBA"
    const u32 ver = 1u;
    st_put(out, magic); st_put(out, ver);
    bus.serialize(out);
    cpu.serialize(out);
    st_put(out, apu_cyc_acc_);
    st_put(out, apu_prev_l_); st_put(out, apu_prev_r_);
    st_put(out, apu_curr_l_); st_put(out, apu_curr_r_);
    st_put(out, apu_lp_l_); st_put(out, apu_lp_r_);
    st_put(out, apu_bq_z1_l_); st_put(out, apu_bq_z2_l_);
    st_put(out, apu_bq_z1_r_); st_put(out, apu_bq_z2_r_);
    st_put(out, resamp_pos_); st_put(out, pull_pos_);
    st_put(out, dc_in_l_); st_put(out, dc_in_r_); st_put(out, dc_out_l_); st_put(out, dc_out_r_);
    st_put(out, line_cycles_); st_put(out, vcount_); st_put(out, frame_cycles_); st_put(out, in_hblank_);
}

bool GBA::load_state(const u8* data, size_t len) {
    if (!data || len < 8) return false;
    // Carregamento "tudo ou nada": se o arquivo estiver cortado ou for de outra versão, volta ao
    // estado de antes em vez de deixar o jogo meio carregado.
    const std::vector<u8> backup = save_state();
    // Estado gravado com outro tipo de save (quando a opção forçava errado) traria o chip
    // errado de volta: recusa e mantém o jogo como está.
    if (load_state_raw(data, len) && bus.save_config_ok()) return true;
    load_state_raw(backup.data(), backup.size());
    return false;
}

bool GBA::load_state_raw(const u8* data, size_t len) {
    if (!data || len < 8) return false;
    size_t pos = 0;
    u32 magic = 0, ver = 0;
    if (!st_get(data, len, pos, magic) || !st_get(data, len, pos, ver) || magic != 0x41424741u || ver != 1u)
        return false;
    if (!bus.deserialize(data, len, pos) || !cpu.deserialize(data, len, pos)) return false;
    if (!st_get(data, len, pos, apu_cyc_acc_) ||
        !st_get(data, len, pos, apu_prev_l_) || !st_get(data, len, pos, apu_prev_r_) ||
        !st_get(data, len, pos, apu_curr_l_) || !st_get(data, len, pos, apu_curr_r_) ||
        !st_get(data, len, pos, apu_lp_l_) || !st_get(data, len, pos, apu_lp_r_) ||
        !st_get(data, len, pos, apu_bq_z1_l_) || !st_get(data, len, pos, apu_bq_z2_l_) ||
        !st_get(data, len, pos, apu_bq_z1_r_) || !st_get(data, len, pos, apu_bq_z2_r_) ||
        !st_get(data, len, pos, resamp_pos_) || !st_get(data, len, pos, pull_pos_) ||
        !st_get(data, len, pos, dc_in_l_) || !st_get(data, len, pos, dc_in_r_) ||
        !st_get(data, len, pos, dc_out_l_) || !st_get(data, len, pos, dc_out_r_) ||
        !st_get(data, len, pos, line_cycles_) || !st_get(data, len, pos, vcount_) ||
        !st_get(data, len, pos, frame_cycles_) || !st_get(data, len, pos, in_hblank_))
        return false;
    apu_wr_ = apu_rd_ = 0;
    return true;
}

namespace {
bool parse_hex_u32(const char* s, size_t len, u32& out) {
    if (!len || len > 8) return false;
    u32 v = 0;
    for (size_t i = 0; i < len; ++i) {
        char ch = s[i];
        u32 d = 0;
        if (ch >= '0' && ch <= '9') d = (u32)(ch - '0');
        else if (ch >= 'A' && ch <= 'F') d = (u32)(ch - 'A' + 10);
        else if (ch >= 'a' && ch <= 'f') d = (u32)(ch - 'a' + 10);
        else return false;
        v = (v << 4) | d;
    }
    out = v;
    return true;
}

void ar_v1_decrypt(u32& op, u32& val) {
    static constexpr u32 kKey[4] = {0x09F4FBBDu, 0x9681884Au, 0x352027E9u, 0xF3DEE5A7u};
    u32 sum = 0xC6EF3720u;
    for (int i = 0; i < 32; ++i) {
        val -= ((op << 4) + kKey[2]) ^ (op + sum) ^ ((op >> 5) + kKey[3]);
        op -= ((val << 4) + kKey[0]) ^ (val + sum) ^ ((val >> 5) + kKey[1]);
        sum -= 0x9E3779B9u;
    }
}
} // namespace

void GBA::set_cheats(const std::vector<std::string>& codes) {
    cheats_.clear();
    for (const auto& raw : codes) {
        std::string hex;
        hex.reserve(raw.size());
        for (char ch : raw) {
            if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F') || (ch >= 'a' && ch <= 'f')) {
                hex.push_back(ch);
            } else if ((ch == '\n' || ch == '\r') && !hex.empty()) {
                if (hex.size() == 12 || hex.size() == 16) {
                    u32 w1 = 0, w2 = 0;
                    if (parse_hex_u32(hex.data(), 8, w1) && parse_hex_u32(hex.data() + 8, hex.size() - 8, w2)) {
                        if (hex.size() == 12) {
                            u32 type = w1 >> 28;
                            u32 addr = 0x02000000u | (w1 & 0x00FFFFFFu);
                            if ((w1 >> 24) == 0x03 || (w1 >> 24) == 0x33 || (w1 >> 24) == 0x83 || (w1 >> 24) == 0xD3 || (w1 >> 24) == 0x73)
                                addr = 0x03000000u | (w1 & 0x00007FFFu);
                            if (type == 3) cheats_.push_back({0, addr, w2 & 0xFFu});
                            else if (type == 8) cheats_.push_back({1, addr, w2 & 0xFFFFu});
                            else if (type == 6) cheats_.push_back({3, 0x08000000u | (w1 & 0x01FFFFFFu), w2 & 0xFFFFu});
                            else if (type == 0xD) cheats_.push_back({4, addr, w2 & 0xFFFFu});
                            else if (type == 7) cheats_.push_back({5, addr, w2 & 0xFFFFu});
                        } else {
                            u8 top = (u8)(w1 >> 24);
                            if (top >= 0x02 && top <= 0x09) {
                                if (top == 0x08 || top == 0x09) cheats_.push_back({3, w1, w2 & 0xFFFFu});
                                else if (w2 <= 0xFFu) cheats_.push_back({0, w1, w2});
                                else if (w2 <= 0xFFFFu) cheats_.push_back({1, w1, w2});
                                else cheats_.push_back({2, w1, w2});
                            } else {
                                u32 op = w1, val = w2;
                                ar_v1_decrypt(op, val);
                                u8 arType = (u8)(op >> 24);
                                u32 arAddr = (op & 0x00FFFFFFu) | (((op >> 20) & 0xFu) == 3 ? 0x03000000u : 0x02000000u);
                                if (arType == 0x00 && op != 0) cheats_.push_back({0, arAddr, val & 0xFFu});
                                else if (arType == 0x02) cheats_.push_back({1, arAddr, val & 0xFFFFu});
                                else if (arType == 0x04) cheats_.push_back({2, arAddr, val});
                            }
                        }
                    }
                    hex.clear();
                } else {
                    hex.clear();
                }
            }
        }
        if (hex.size() == 12 || hex.size() == 16) {
            u32 w1 = 0, w2 = 0;
            if (parse_hex_u32(hex.data(), 8, w1) && parse_hex_u32(hex.data() + 8, hex.size() - 8, w2)) {
                if (hex.size() == 12) {
                    u32 type = w1 >> 28;
                    u32 addr = 0x02000000u | (w1 & 0x00FFFFFFu);
                    if ((w1 >> 24) == 0x03 || (w1 >> 24) == 0x33 || (w1 >> 24) == 0x83 || (w1 >> 24) == 0xD3 || (w1 >> 24) == 0x73)
                        addr = 0x03000000u | (w1 & 0x00007FFFu);
                    if (type == 3) cheats_.push_back({0, addr, w2 & 0xFFu});
                    else if (type == 8) cheats_.push_back({1, addr, w2 & 0xFFFFu});
                    else if (type == 6) cheats_.push_back({3, 0x08000000u | (w1 & 0x01FFFFFFu), w2 & 0xFFFFu});
                    else if (type == 0xD) cheats_.push_back({4, addr, w2 & 0xFFFFu});
                    else if (type == 7) cheats_.push_back({5, addr, w2 & 0xFFFFu});
                } else {
                    u8 top = (u8)(w1 >> 24);
                    if (top >= 0x02 && top <= 0x09) {
                        if (top == 0x08 || top == 0x09) cheats_.push_back({3, w1, w2 & 0xFFFFu});
                        else if (w2 <= 0xFFu) cheats_.push_back({0, w1, w2});
                        else if (w2 <= 0xFFFFu) cheats_.push_back({1, w1, w2});
                        else cheats_.push_back({2, w1, w2});
                    } else {
                        u32 op = w1, val = w2;
                        ar_v1_decrypt(op, val);
                        u8 arType = (u8)(op >> 24);
                        u32 arAddr = (op & 0x00FFFFFFu) | (((op >> 20) & 0xFu) == 3 ? 0x03000000u : 0x02000000u);
                        if (arType == 0x00 && op != 0) cheats_.push_back({0, arAddr, val & 0xFFu});
                        else if (arType == 0x02) cheats_.push_back({1, arAddr, val & 0xFFFFu});
                        else if (arType == 0x04) cheats_.push_back({2, arAddr, val});
                    }
                }
            }
        }
    }
}

void GBA::apply_cheats() {
    for (size_t i = 0; i < cheats_.size(); ++i) {
        const auto& c = cheats_[i];
        switch (c.kind) {
            case 0: bus.write8(c.addr, (u8)c.val); break;
            case 1: bus.write16(c.addr, (u16)c.val); break;
            case 2: bus.write32(c.addr, c.val); break;
            case 3: {
                u32 off = c.addr & 0x01FFFFFEu;
                if (off + 2 <= bus.rom.size()) {
                    u16 v = (u16)c.val;
                    std::memcpy(&bus.rom[off], &v, 2);
                }
                break;
            }
            case 4:
                if (bus.read16(c.addr) != (u16)c.val) ++i;
                break;
            case 5:
                if (bus.read16(c.addr) == (u16)c.val) ++i;
                break;
            default: break;
        }
    }
}

}  // namespace gba
