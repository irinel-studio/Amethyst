#pragma once
// ============================================================================
//  snes_core - núcleo próprio de Super Nintendo (C++17)
//
//  Partes:
//    snes_cpu.hpp   CPU 65816 (template sobre o barramento)
//    snes_core.cpp  sistema: cartucho (LoROM/HiROM/ExHiROM), barramento, registradores da CPU,
//                   DMA/HDMA, temporização das linhas, controle, save states, som (saída)
//    snes_ppu.cpp   vídeo: modos 0 a 7, sprites, janelas, color math, mosaico, brilho
//    snes_apu.cpp   som: SPC700 + DSP (8 vozes BRR, ADSR/GAIN, eco, ruído)
//
//  Ritmo: um run_frame() = um quadro de vídeo (262 linhas NTSC / 312 PAL). Quem cadencia os quadros
//  é a tela (EmuThread), e o som só se ajusta a ela com rateCorrection, como no GB/GBA.
// ============================================================================
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "snes_cpu.hpp"
#include "snes_spc.hpp"

class AudioEngine;

namespace snes {

constexpr int kScreenW = 256, kScreenH = 224;
constexpr int kCyclesPerLine = 1364;          // ciclos do relógio mestre por linha

// Botões (use com Snes::set_keys, 1 = apertado). Mesma ordem de bits do controle de verdade.
namespace Key {
enum : u16 { R = 1 << 4, L = 1 << 5, X = 1 << 6, A = 1 << 7, Right = 1 << 8, Left = 1 << 9, Down = 1 << 10,
             Up = 1 << 11, Start = 1 << 12, Select = 1 << 13, Y = 1 << 14, B = 1 << 15 };
}

class Snes;

// ----------------------------------------------------------------------------
// PPU (vídeo)
class Ppu {
public:
    Ppu() { init_tables(); }
    void reset();
    u8   read(u16 reg, u8 mdr);          // $2134-$213F
    void write(u16 reg, u8 v);           // $2100-$2133
    void render_line(int y, u32* out);   // y = 1..224 (linha da tela)
    void frame_start();
    void latch_counters(int h, int v);
    void reload_oam_address();
    bool force_blank() const { return inidisp_ & 0x80; }
    bool overscan() const { return setini_ & 0x04; }
    void serialize(std::vector<u8>& out) const;
    bool deserialize(const u8* d, size_t len, size_t& pos);

    const u32* color_lut = nullptr;      // BGR555 -> cor da tela
    bool vram_writable = true;           // a VRAM só aceita escrita no VBlank ou com a tela desligada
    bool pal = false;
    bool interlace_field = false;

    // Memórias
    std::array<u16, 0x8000> vram{};
    std::array<u16, 0x100>  cgram{};
    std::array<u8, 544>     oam{};

private:
    // --- registradores (tudo entre regs_begin_ e regs_end_ entra no save state)
    u8  regs_begin_ = 0;
    u8  inidisp_ = 0x80, obsel_ = 0, bgmode_ = 0, mosaic_ = 0, bgsc_[4]{}, bgnba_[2]{};
    u16 bghofs_[4]{}, bgvofs_[4]{};
    u8  bgofs_latch_ = 0, bghofs_latch_ = 0, m7_latch_ = 0;
    u8  vmain_ = 0x80;
    u16 vmaddr_ = 0, vram_prefetch_ = 0;
    u8  m7sel_ = 0;
    s16 m7a_ = 0, m7b_ = 0, m7c_ = 0, m7d_ = 0, m7x_ = 0, m7y_ = 0, m7hofs_ = 0, m7vofs_ = 0;
    u8  cgadd_ = 0; bool cg_hi_ = false; u8 cg_latch_ = 0;
    u16 oamadd_ = 0, oamadd_reload_ = 0; u8 oam_latch_ = 0; bool oam_prio_ = false;
    u8  w12sel_ = 0, w34sel_ = 0, wobjsel_ = 0, wh_[4]{}, wbglog_ = 0, wobjlog_ = 0;
    u8  tm_ = 0, ts_ = 0, tmw_ = 0, tsw_ = 0, cgwsel_ = 0, cgadsub_ = 0;
    u16 fixed_color_ = 0;
    u8  setini_ = 0;
    u16 hlatch_ = 0, vlatch_ = 0; bool hflip_ = false, vflip_ = false; bool counters_latched_ = false;
    u8  ppu1_mdr_ = 0, ppu2_mdr_ = 0;
    bool range_over_ = false, time_over_ = false;
    u8  regs_end_ = 0;

    // --- desenho de uma linha
    struct Layer { u16 col[256]; u8 z[256]; u8 layer[256]; u8 obj_math[256]; };   // z = 0: transparente
    Layer main_{}, sub_{};
    u16 bright_tab_[16][32]{};
    int  field_ = -1;
    void init_tables();
    void compose_line(int y, int field, u16* out);
    void vram_increment();
    u16  vram_remap() const;
    void draw_bg(int bg, int y, int bpp, Layer& L, int zlo, int zhi, bool opt, int phase);
    void draw_bg_mode7(int y, Layer& L, int z1, int z2lo, int z2hi, bool bg1, bool bg2);
    void eval_obj(int y);
    int  obj_row(int line, int sy) const;
    void draw_obj(Layer& L, const u8* zprio, const u8* wmask, bool use_win);
    void build_window(int sel, int log, u8* mask);
    void win_layer(int layer, u8* mask);
    u16  palette_bg(int bg, int pal, int bpp, u8 idx) const;

    u8 obj_line_col_[256]{}, obj_line_pal_[256]{}, obj_line_prio_[256]{};
};

// ----------------------------------------------------------------------------
// APU: SPC700 + DSP + 64 KB de RAM de som. Roda "atrás" da CPU e alcança quando a CPU fala com ele.
class Apu {
public:
    Apu() : spc(*this) { init_tables(); }
    void reset();
    void run(int master_cycles);               // anda o equivalente a master_cycles do relógio mestre
    u8   cpu_read(int port) const { return out_[port & 3]; }
    void cpu_write(int port, u8 v) { in_[port & 3] = v; }
    void serialize(std::vector<u8>& out) const;
    bool deserialize(const u8* d, size_t len, size_t& pos);

    // Amostras de 32 kHz geradas desde a última coleta (estéreo intercalado)
    static constexpr int kSampleCap = 4096;
    s16 samples[kSampleCap * 2]{};
    int sample_count = 0;
    s64 master_hz = 21477272;

    // Barramento do SPC700
    u8   read(u16 a);
    void write(u16 a, u8 v);

    Spc700<Apu> spc;
    std::array<u8, 0x10000> ram{};

private:
    s64 frac_ = 0;
    int budget_ = 0;
    void tick(int cycles);                     // timers e DSP
    int  ipl_step();                           // carregador de inicialização (IPL) feito em C++
    bool ipl_enabled() const { return control_ & 0x80; }

    // ---- estado (tudo entre apu_begin_ e apu_end_ entra no save state)
    u8  apu_begin_ = 0;
    u8  in_[4]{}, out_[4]{};
    u8  control_ = 0xB0, dsp_addr_ = 0;
    u8  timer_target_[3]{}, timer_div_[3]{}, timer_out_[3]{};
    int timer_acc_[3]{};
    int cycle_acc_ = 0;                        // ciclos do SPC até a próxima amostra (32 por amostra)
    u8  ipl_state_ = 0;
    u8  ipl_y_ = 0;
    u8  dsp_regs_[128]{};
    struct Voice {
        u16 brr_addr = 0;
        int brr_off = 1;
        u8  brr_header = 0;
        s16 buf[24]{};                         // 12 amostras decodificadas (duplicadas para não precisar dar a volta)
        int buf_pos = 0;
        int interp_pos = 0;
        int env = 0, hidden_env = 0;
        int env_mode = 0;                      // 0=release, 1=attack, 2=decay, 3=sustain
        int kon_delay = 0;
        int out = 0;
    } v_[8];
    int  noise_ = 0x4000;
    int  counter_ = 0;
    int  echo_pos_ = 0, echo_len_ = 0;
    s16  echo_hist_[8][2]{};
    int  echo_hist_pos_ = 0;
    u8   kon_latch_ = 0, endx_ = 0;
    bool every_other_ = false;
    u8  apu_end_ = 0;

    // ---- DSP
    s16  gauss_[256][4]{};
    void init_tables();
    void dsp_write(u8 a, u8 v);
    void dsp_sample();
    void decode_brr(Voice& v);
    bool rate_tick(int rate) const;
    void run_envelope(int i);
    u8   vreg(int i, int r) const { return dsp_regs_[(i << 4) | r]; }
};

// ----------------------------------------------------------------------------
class Snes {
public:
    Snes();
    bool load_rom(const u8* data, size_t size);
    void reset();
    void run_frame(AudioEngine* audio = nullptr, bool mute = false, float vol = 1.0f, bool skipRender = false);
    void set_keys(u16 pressed) { keys_ = pressed; }
    void set_audio_filter(int mode) { audio_filter_ = mode; }   // 0=Nítido, 1=Suave, 2=Puro
    void set_lcd_color(bool on) { lcd_req_.store(on, std::memory_order_relaxed); }
    void set_cheats(const std::vector<std::string>& codes);
    const u32* framebuffer() const { return fb_.data(); }
    bool is_pal() const { return pal_; }
    double frame_rate() const { return pal_ ? 50.0070 : 60.0988; }

    // Bateria (SRAM)
    bool save_dirty() const { return sram_dirty_; }
    void clear_save_dirty() { sram_dirty_ = false; }
    const u8* save_data() const { return sram_.data(); }
    size_t save_size() const { return sram_.size(); }
    void load_save_data(const u8* d, size_t len);
    size_t rom_size() const { return rom_.size(); }
    const std::string& title() const { return title_; }
    int map_mode() const { return (int)map_; }

    std::vector<u8> save_state() const;
    void save_state_into(std::vector<u8>& out) const;
    bool load_state(const u8* data, size_t len);

    // Barramento usado pela CPU
    u8   read(u32 a);
    void write(u32 a, u8 v);
    void idle() { tick(6); }

    Cpu65816<Snes> cpu;
    Ppu ppu;
    Apu apu;
    std::vector<s16>* audio_tap = nullptr;   // ferramentas de teste: cópia do som de 32 kHz

private:
    // ---------------- cartucho
    enum Map { LoROM, HiROM, ExHiROM };
    std::vector<u8> rom_;
    std::vector<u8> sram_;
    u32 sram_mask_ = 0;
    Map map_ = LoROM;
    bool pal_ = false;
    bool sram_dirty_ = false;
    std::string title_;
    int  score_header(u32 off) const;
    u32  rom_addr(u32 bank, u32 addr) const;   // endereço da CPU -> deslocamento na ROM (já espelhado)
    u32  mirror(u32 addr, u32 size) const;
    // Tabela de páginas de 4 KB para os acessos rápidos (ROM e WRAM)
    const u8* rpage_[4096]{};
    u8* wpage_[4096]{};
    void build_pages();
    std::array<u8, 0x20000> wram_{};

    // ---------------- estado do sistema (tudo entre sys_begin_ e sys_end_ entra no save state)
    u8  sys_begin_ = 0;
    u32 wram_addr_ = 0;                        // $2181-$2183
    u8  mdr_ = 0;                              // "open bus": último valor no barramento
    u8  nmitimen_ = 0, wrio_ = 0xFF, wrmpya_ = 0xFF, memsel_ = 0;
    u16 wrdiv_ = 0xFFFF, rddiv_ = 0, rdmpy_ = 0, htime_ = 0x1FF, vtime_ = 0x1FF;
    bool nmi_flag_ = false, irq_flag_ = false;
    u64 autojoy_busy_until_ = 0;
    u16 joy_[4]{};
    u32 joy_shift_ = 0; bool joy_strobe_ = false;
    u8  hdmaen_ = 0;
    u64 master_ = 0;                           // ciclos do relógio mestre desde o reset
    int hpos_ = 0, vpos_ = 0;
    int apu_pending_ = 0;                      // ciclos que o APU ainda não andou
    bool hdma_line_done_ = false, render_line_done_ = false, refresh_done_ = false;
    bool frame_done_ = false;
    bool in_vblank_ = false;
    u8  sys_end_ = 0;

    u16 keys_ = 0;
    int lines_ = 262;
    u8  read_slow(u32 a);
    void write_slow(u32 a, u8 v);
    u8  read_io(u16 a);
    void write_io(u16 a, u8 v);
    u8  read_bbus(u8 reg);
    void write_bbus(u8 reg, u8 v);

    // ---------------- DMA / HDMA
    struct Dma {
        u8 ctrl = 0xFF, bbad = 0xFF, a1b = 0xFF, dasb = 0xFF, nltr = 0xFF, unused = 0xFF;
        u16 a1t = 0xFFFF, das = 0xFFFF, a2a = 0xFFFF;
        bool hdma_do = false, hdma_done = false;
    } dma_[8];
    void run_dma(u8 mask);
    void hdma_init();
    void hdma_run();
    u8   dma_read_a(u32 a);
    void dma_write_a(u32 a, u8 v);

    // ---------------- tempo
    void tick(int cycles);
    void new_line();
    void check_irq_point(int from, int to);
    int  access_speed(u32 a) const;

    // ---------------- vídeo
    std::array<u32, kScreenW * kScreenH> fb_{};
    std::array<u32, 32768> color_lut_{};
    std::atomic<bool> lcd_req_{false};
    bool lcd_on_ = false;
    bool skip_render_ = false;
    void build_color_lut();

    // ---------------- som (saída)
    int audio_filter_ = 0;
    double resamp_pos_ = 0.0;
    float prev_l_ = 0, prev_r_ = 0, curr_l_ = 0, curr_r_ = 0;
    float bq_z1_l_ = 0, bq_z2_l_ = 0, bq_z1_r_ = 0, bq_z2_r_ = 0;
    float dc_in_l_ = 0, dc_in_r_ = 0, dc_out_l_ = 0, dc_out_r_ = 0;
    void flush_audio(AudioEngine* audio, bool mute, float vol);

    // ---------------- trapaças (Pro Action Replay / Game Genie)
    struct Cheat { u32 addr; u8 val; bool rom; };
    std::vector<Cheat> cheats_;
    void apply_cheats();
};

}  // namespace snes
