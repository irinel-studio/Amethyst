#pragma once
// ============================================================================
//  sms_core - núcleo próprio de Master System e Game Gear (C++17), escrito do zero
//
//  Partes:
//    sms_z80.hpp   CPU Z80 (template sobre o barramento)
//    sms_core.cpp  sistema: cartucho (mappers Sega e Codemasters, RAM de bateria), portas de E/S,
//                  VDP (modo 4 do TMS9918 estendido: fundo, sprites, rolagem, interrupções de
//                  linha/quadro), PSG SN76489, controle, save states, trapaças e saída de som
//
//  Game Gear = mesmo hardware com tela de 160x144 (janela do centro de 256x192), paleta de 12 bits,
//  botão Start numa porta própria e som estéreo (porta $06).
//
//  Ritmo: um run_frame() = um quadro de vídeo (262 linhas de 228 ciclos do Z80 a 3,579545 MHz =
//  59,92 Hz). Quem cadencia os quadros é a tela (EmuThread); o som só se ajusta a ela com
//  rateCorrection, como no GB/GBA/SNES.
// ============================================================================
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "sms_z80.hpp"

class AudioEngine;

namespace sms {

constexpr int kScreenW = 256, kScreenH = 192;   // Master System (192 linhas; 224 no modo estendido)
constexpr int kMaxH = 224;
constexpr int kGgW = 160, kGgH = 144;           // Game Gear
constexpr int kCyclesPerLine = 228;
constexpr int kLinesPerFrame = 262;
constexpr int kLinesPerFramePal = 313;
constexpr double kClockNtsc = 3579545.0, kClockPal = 3546893.0;
constexpr double kFrameRate = kClockNtsc / (kCyclesPerLine * kLinesPerFrame);              // 59,92 Hz
constexpr double kFrameRatePal = kClockPal / (kCyclesPerLine * kLinesPerFramePal);         // 49,70 Hz

// Botões (use com Sms::set_keys, 1 = apertado)
namespace Key {
enum : u16 { Up = 1, Down = 2, Left = 4, Right = 8, B1 = 0x10, B2 = 0x20, Start = 0x40 };
}

class Sms;

// ----------------------------------------------------------------------------
// PSG SN76489: 3 tons + ruído
class Psg {
public:
    void reset();
    void write(u8 v);
    void tick();                       // um passo do chip (a cada 16 ciclos do Z80)
    float out_l = 0, out_r = 0;        // saída da última chamada de tick()
    u8 stereo = 0xFF;                  // Game Gear, porta $06
    void serialize(std::vector<u8>& out) const;
    bool deserialize(const u8* d, size_t len, size_t& pos);

private:
    u16 tone_[3]{};
    u8  vol_[4]{};                     // atenuação 0..15 (15 = mudo)
    u8  noise_ = 0;
    u8  latch_ = 0;
    int cnt_[4]{};
    bool outb_[4]{};
    u16 lfsr_ = 0x8000;
    bool nflip_ = false;
    float vtab_[16]{};
    bool vtab_ok_ = false;
};

// ----------------------------------------------------------------------------
// VDP
class Vdp {
public:
    void reset();
    u8   read_data();
    u8   read_status();
    void write_data(u8 v);
    void write_ctrl(u8 v);
    bool irq() const { return ((status & 0x80) && (reg[1] & 0x20)) || (hint_pending && (reg[0] & 0x10)); }
    void start_line(int ln);           // contador de linha e interrupções (início da linha ln)
    void render_line(int y, u32* out); // y = 0..191: 256 pixels
    // Altura da tela ativa: 192 (padrão), 224 ou 240 (modo 4 estendido). A imagem entregue tem no máximo 224.
    int  height() const { return (reg[0] & 4) && (reg[0] & 2) ? ((reg[1] & 0x10) ? 224 : (reg[1] & 0x08) ? 240 : 192) : 192; }
    int  visible_height() const { const int h = height(); return h > kMaxH ? kMaxH : h; }
    u8   vcounter(int ln, bool pal) const;
    void serialize(std::vector<u8>& out) const;
    bool deserialize(const u8* d, size_t len, size_t& pos);
    void rebuild_palette();

    bool gg = false;
    bool lcd = false;                  // ajuste de cor de "tela de verdade"
    u8 reg[16]{};
    u8 status = 0;
    bool hint_pending = false;
    std::array<u8, 0x4000> vram{};
    std::array<u8, 64> cram{};
    u32 pal[32]{};                     // cores já convertidas (ABGR)
    u32 tms[16]{};                     // paleta fixa dos modos clássicos do TMS9918 (SG-1000)

private:
    u16 addr_ = 0;
    u8  code_ = 0, latch_ = 0, rbuf_ = 0, ggl_ = 0;
    bool second_ = false;
    int line_counter_ = 0;
    void render_legacy(int y, u32* out);   // modos 0 a 3 do TMS9918 (jogos de SG-1000)
    u32 convert(int i) const;
    void cram_write(u16 a, u8 v);
};

// ----------------------------------------------------------------------------
class Sms {
public:
    Sms();
    // gg = Game Gear; pal = Master System europeu (313 linhas, 49,70 Hz); sg = SG-1000 (sem mapper, VDP no NMI)
    bool load_rom(const u8* data, size_t size, bool gg, bool pal = false, bool sg = false);
    void reset();
    void run_frame(AudioEngine* audio = nullptr, bool mute = false, float vol = 1.0f, bool skipRender = false);
    void set_keys(u16 pressed);
    void set_audio_filter(int mode) { audio_filter_ = mode; }   // 0=Nítido, 1=Suave, 2=Puro
    void set_lcd_color(bool on) { lcd_req_.store(on, std::memory_order_relaxed); }
    void set_cheats(const std::vector<std::string>& codes);
    const u32* framebuffer() const { return fb_.data(); }
    bool is_gg() const { return gg_; }
    bool is_pal() const { return pal_; }
    bool is_sg() const { return sg_; }
    int width() const { return gg_ ? kGgW : kScreenW; }
    int height() const { return gg_ ? kGgH : vdp.visible_height(); }
    double frame_rate() const { return pal_ ? kFrameRatePal : kFrameRate; }

    // Bateria (RAM do cartucho)
    bool save_dirty() const { return sram_dirty_; }
    void clear_save_dirty() { sram_dirty_ = false; }
    const u8* save_data() const { return sram_.data(); }
    size_t save_size() const { return sram_used_ ? sram_.size() : 0; }
    void load_save_data(const u8* d, size_t len);
    size_t rom_size() const { return rom_.size(); }
    int mapper() const { return (int)mapper_; }

    std::vector<u8> save_state() const;
    void save_state_into(std::vector<u8>& out) const;
    bool load_state(const u8* data, size_t len);

    // Barramento usado pela CPU
    u8   read(u16 a);
    void write(u16 a, u8 v);
    u8   in(u16 port);
    void out(u16 port, u8 v);
    bool irq() { return !sg_ && vdp.irq(); }

    Z80<Sms> cpu;
    Vdp vdp;
    Psg psg;
    std::vector<float>* audio_tap = nullptr;   // ferramentas de teste: cópia do som (estéreo, na taxa do PSG)

private:
    enum Mapper { Sega, Codemasters, None };
    std::vector<u8> rom_;
    std::array<u8, 0x2000> ram_{};
    std::vector<u8> sram_;             // 2 bancos de 16 KB
    Mapper mapper_ = Sega;
    int banks_ = 1;
    bool gg_ = false, pal_ = false, sg_ = false;
    bool irq_prev_ = false;
    bool sram_dirty_ = false, sram_used_ = false;
    bool detect_codemasters() const;

    u8  bank_[3]{0, 1, 2};             // banco de cada "slot" de 16 KB
    u8  ctl_fffc_ = 0;                 // bit 3 = RAM do cartucho em $8000, bit 2 = qual banco
    u8  io_ctl_ = 0xFF;
    u8  mem_ctl_ = 0;
    u16 keys_ = 0;
    bool start_prev_ = false;
    int hlatch_ = 0;
    int line_ = 0;
    int line_cycles_ = 0;
    int budget_ = 0;
    int psg_acc_ = 0;
    bool skip_render_ = false;

    const u8* rom_page(int slot) const;
    void map_write(u16 a, u8 v);

    // vídeo
    std::array<u32, kScreenW * kMaxH> fb_{};
    std::atomic<bool> lcd_req_{false};
    bool lcd_on_ = false;
    u32 line_buf_[kScreenW]{};

    // som (saída)
    std::vector<float> psg_l_, psg_r_;
    int audio_filter_ = 0;
    double acc_l_ = 0, acc_r_ = 0, filled_ = 0;
    float lp_l_ = 0, lp_r_ = 0;
    float dc_in_l_ = 0, dc_in_r_ = 0, dc_out_l_ = 0, dc_out_r_ = 0;
    void flush_audio(AudioEngine* audio, bool mute, float vol);

    // trapaças: RAM "00AAAAVV" e Game Genie "XXX-XXX-XXX" / "XXX-XXX" (troca o byte lido da ROM)
    struct Cheat { u16 addr; u8 val; };
    std::vector<Cheat> cheats_;
    struct GenieCheat { u16 addr; u8 val; u8 cmp; bool has_cmp; };
    std::vector<GenieCheat> genie_;
    u8 read_raw(u16 a);
};

}  // namespace sms
