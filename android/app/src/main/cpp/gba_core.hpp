#pragma once
// ============================================================================
//  gba_core - núcleo mínimo de emulador de Game Boy Advance (C++17)
//
//  Inclui: CPU ARM7TDMI (ARM + Thumb), barramento/mapa de memória, interrupções,
//          timers, DMA, temporização de vídeo e PPU básica (modos 0, 3, 4, 5).
//  Não inclui (ainda): sprites, modos 1/2, janelas, blend, áudio, save/flash.
//  Assume host little-endian.
// ============================================================================
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

class AudioEngine;

namespace gba {

using u8 = std::uint8_t;   using s8 = std::int8_t;
using u16 = std::uint16_t; using s16 = std::int16_t;
using u32 = std::uint32_t; using s32 = std::int32_t;
using u64 = std::uint64_t; using s64 = std::int64_t;

constexpr int kScreenW = 240, kScreenH = 160;
constexpr int kCyclesPerLine = 1232;   // 960 desenho + 272 HBlank
constexpr int kLinesPerFrame = 228;    // 160 visíveis + 68 VBlank

// Botões (use com GBA::set_keys, 1 = pressionado)
namespace Key {
enum : u16 { A = 1, B = 2, Select = 4, Start = 8, Right = 16, Left = 32,
             Up = 64, Down = 128, R = 256, L = 512 };
}
// Bits de IE/IF
namespace Irq {
enum : u16 { VBlank = 1, HBlank = 2, VCount = 4, Timer0 = 8, Dma0 = 1 << 8, Keypad = 1 << 12 };
}

// Offsets de registradores de I/O (a partir de 0x04000000)
constexpr u32 kDISPCNT = 0x000, kDISPSTAT = 0x004, kVCOUNT = 0x006, kKEYINPUT = 0x130,
              kIE = 0x200, kIF = 0x202, kIME = 0x208;

// ----------------------------------------------------------------------------
class Bus {
public:
    Bus() { reset(); }
    void reset();                                  // limpa RAM/IO (mantém ROM/BIOS)
    bool load_rom(std::vector<u8> data);
    bool load_bios(const std::vector<u8>& data);   // opcional; sem BIOS usa HLE

    inline u8  read8(u32 a);
    inline u16 read16(u32 a);
    inline u32 read32(u32 a);
    inline void write8(u32 a, u8 v);
    inline void write16(u32 a, u16 v);
    inline void write32(u32 a, u32 v);

    void request_irq(u16 mask) { io[kIF >> 1] |= mask; }
    bool irq_pending() const { return (io[kIE >> 1] & io[kIF >> 1] & 0x3FFF) != 0; }
    bool ime() const { return (io[kIME >> 1] & 1) != 0; }

    void tick_timers(int cycles);
    int  next_timer_event(int limit) const;
    void trigger_dma(int timing);                  // 1 = VBlank, 2 = HBlank

    // Memória
    std::array<u8, 0x4000>  bios{};
    std::array<u8, 0x40000> ewram{};
    std::array<u8, 0x8000>  iwram{};
    std::array<u8, 0x400>   pal{};
    // Paleta já convertida para a cor da tela (512 cores, 2 KB): cabe no cache L1 do celular, ao contrário
    // da tabela de 32768 cores. Atualizada a cada escrita na paleta.
    std::array<u32, 512>    pal32{};
    const u32*              color_lut = nullptr;   // RGB555 -> cor da tela (da classe GBA)
    void refresh_pal32() { if (color_lut) for (u32 i = 0; i < 512; ++i) pal32[i] = color_lut[rd_pal(i) & 0x7FFFu]; }
    u16  rd_pal(u32 i) const { u16 v; std::memcpy(&v, &pal[i * 2], 2); return v; }
    std::array<u8, 0x18000> vram{};
    std::array<u8, 0x400>   oam{};
    std::array<u8, 0x10000> sram{};
    std::vector<u8>         rom;
    std::array<u16, 0x200>  io{};                  // 0x400 bytes de I/O
    std::vector<u8>         flash;                 // até 128KB Flash
    u8                      save_kind = 0;         // 0=SRAM, 1=Flash64K, 2=Flash128K
    u8                      flash_state = 0;
    u8                      flash_bank = 0;
    bool                    flash_id = false;
    s32                     bg2_ref_x = 0, bg2_ref_y = 0;
    s32                     bg3_ref_x = 0, bg3_ref_y = 0;
    s8                      fifo_a[32]{}, fifo_b[32]{};
    u8                      fifo_a_rd = 0, fifo_a_wr = 0, fifo_a_cnt = 0;
    u8                      fifo_b_rd = 0, fifo_b_wr = 0, fifo_b_cnt = 0;
    s8                      ds_a = 0, ds_b = 0;
    // Amostra anterior de cada canal (a que estava no DAC antes do último estouro do timer).
    // Serve para ligar uma amostra à outra em linha reta em vez de "degraus" (ver ds_interp_avg).
    s8                      ds_prev_a = 0, ds_prev_b = 0;
    // Soma de ds_a/ds_b ponderada pelos ciclos dentro da janela atual de 512 ciclos (1 amostra de 32768 Hz).
    // O som do jogo sai do FIFO num ritmo próprio (ex.: 13379 Hz) que não divide 32768 Hz; pegar só o valor
    // do instante do tique faz cada amostra durar 2 ou 3 tiques de forma irregular e gera chiado/aspereza.
    // Com a média no tempo, cada amostra conta exatamente pelo tempo em que ficou no DAC.
    float                   ds_sum_a = 0.0f, ds_sum_b = 0.0f;
    s32                     ds_sum_cyc = 0;
    // Valor médio do canal DirectSound (0=A, 1=B) nos próximos `cycles` ciclos, ligando a amostra anterior
    // à atual em linha reta conforme o timer avança. Os degraus do DAC (cada amostra parada até a próxima)
    // criam cópias espelhadas da música acima de ~6 kHz (o chiado); a interpolação linear as corta ~25 dB.
    float ds_interp_avg(int ch, int cycles) const;
    u8                      wave_ram[32]{};
    struct PsgCh {
        bool on = false;
        int len = 0;
        int env_vol = 0, env_period = 0, env_cnt = 0;
        bool env_up = false;
        u16 sweep_shadow = 0;
        u8 sweep_cnt = 0;
        bool sweep_on = false;
        float phase = 0.0f;
        u16 lfsr = 0x7FFF;
    } psg[4]{};
    int frame_seq_acc = 0, frame_seq_step = 0;
    u8 active_timers_mask = 0;
    void psg_write(u32 off, u16 v, bool can_trigger = true);
    void step_apu_32768(float& outL, float& outR);
    void push_fifo8(int ch, u8 val);
    void push_fifo(int ch, u32 val);
    void push_fifo16(int ch, u16 val);
    void trigger_fifo_dma_for(u32 fifo_addr, int fallback_ch);

    u16  keyinput = 0x3FF;                         // ativo em 0
    bool halted = false;
    u32  write_count = 0;                          // conta escritas na memória (detector de laço ocioso)
    bool bios_loaded = false;
    bool save_dirty = false;
    bool has_rtc = false;
    u32  last_bios_op = 0xE129F000u;
    u32  cpu_pc = 0x08000000u;
    bool cpu_thumb = false;                        // modo da instrução atual (para o "open bus")
    u32  open_bus() const;                         // valor lido de endereço sem nada mapeado

    const u8* save_data() const;
    size_t    save_size() const;
    bool      has_eeprom() const { return has_eeprom_; }
    bool      save_config_ok() const { return !save_detected_ || (has_eeprom_ == rom_eeprom_ && save_kind == rom_save_kind_); }
    void      load_save_data(const u8* data, size_t len);
    void      apply_save_override(int kind);       // 0=Auto, 1=SRAM, 2=Flash64, 3=Flash128, 4=EEPROM
    bool      serialize(std::vector<u8>& out) const;
    bool      deserialize(const u8* data, size_t len, size_t& pos);
    u32       dma_dst(int i) const { return dma_[i].dst; }   // registro de som (PC)

private:
    u8  read_slow8(u32 a);
    u16 read_slow16(u32 a);
    u32 read_slow32(u32 a);
    void write_slow8(u32 a, u8 v);
    void write_slow16(u32 a, u16 v);
    void write_slow32(u32 a, u32 v);
    template <class T> T    read_slow(u32 a);
    template <class T> void write_slow(u32 a, T v);
    template <class T> T    io_read(u32 a);
    template <class T> void io_write(u32 a, T v);
    u16  io_read16(u32 off);
    void io_write16(u32 off, u16 v);
    void install_stub_bios();
    void timer_inc(int i);
    void latch_dma_src_dst(int i);
    void latch_dma_count(int i);
    void run_dma(int i);

    struct Timer { u16 counter = 0; u32 acc = 0; } timers_[4];
    struct Dma { u32 src = 0, dst = 0, count = 0; bool dirty_src = false; } dma_[4];
    std::vector<u8> eeprom_;
    u8 eeprom_state_ = 0;
    u16 eeprom_addr_ = 0;
    u8 eeprom_bits_ = 0;
    u64 eeprom_shift_ = 0;
    bool eeprom_is_14bit_ = false;
    bool has_eeprom_ = false;
    bool save_detected_ = false;                   // a ROM traz a marca do tipo de save
    bool rom_eeprom_ = false;
    u8   rom_save_kind_ = 0;
    u8 gpio_data_ = 0, gpio_dir_ = 0, gpio_ctrl_ = 0;
    u8 rtc_ctrl_ = 0x40, rtc_state_ = 0, rtc_cmd_ = 0, rtc_bit_ = 0, rtc_byte_idx_ = 0, rtc_prev_clk_ = 0, rtc_prev_cs_ = 0;
    u8 rtc_bytes_[7]{};
    void rtc_latch_time();
    void rtc_write_gpio(u32 a, u16 v);
    u16  rtc_read_gpio(u32 a) const;
};

inline u8 Bus::read8(u32 a) {
    const u32 region = a >> 24;
    if (region >= 0x8 && region <= 0xD) {
        const u32 o = a & 0x1FFFFFFu;
        if (has_rtc && (gpio_ctrl_ & 1) && o >= 0xC4u && o <= 0xC9u) return read_slow8(a);
        if (has_eeprom_ && region == 0xD && (rom.size() <= 0x1000000u || a >= 0x0DFFFF00u)) return read_slow8(a);
        if (o < rom.size()) return rom[o];
        return read_slow8(a);
    }
    if (region == 3) return iwram[a & 0x7FFFu];
    if (region == 2) return ewram[a & 0x3FFFFu];
    return read_slow8(a);
}

inline u16 Bus::read16(u32 a) {
    a &= ~1u;
    const u32 region = a >> 24;
    if (region >= 0x8 && region <= 0xD) {
        const u32 o = a & 0x1FFFFFFu;
        if (has_rtc && (gpio_ctrl_ & 1) && o >= 0xC4u && o <= 0xC9u) return read_slow16(a);
        if (has_eeprom_ && region == 0xD && (rom.size() <= 0x1000000u || a >= 0x0DFFFF00u)) return read_slow16(a);
        if (o + 2 <= rom.size()) { u16 v; std::memcpy(&v, &rom[o], 2); return v; }
        return read_slow16(a);
    }
    if (region == 3) { u16 v; std::memcpy(&v, &iwram[a & 0x7FFFu], 2); return v; }
    if (region == 2) { u16 v; std::memcpy(&v, &ewram[a & 0x3FFFFu], 2); return v; }
    return read_slow16(a);
}

inline u32 Bus::read32(u32 a) {
    a &= ~3u;
    const u32 region = a >> 24;
    if (region >= 0x8 && region <= 0xD) {
        const u32 o = a & 0x1FFFFFFu;
        if (has_rtc && (gpio_ctrl_ & 1) && o >= 0xC4u && o <= 0xC9u) return read_slow32(a);
        if (has_eeprom_ && region == 0xD && (rom.size() <= 0x1000000u || a >= 0x0DFFFF00u)) return read_slow32(a);
        if (o + 4 <= rom.size()) { u32 v; std::memcpy(&v, &rom[o], 4); return v; }
        return read_slow32(a);
    }
    if (region == 3) { u32 v; std::memcpy(&v, &iwram[a & 0x7FFFu], 4); return v; }
    if (region == 2) { u32 v; std::memcpy(&v, &ewram[a & 0x3FFFFu], 4); return v; }
    return read_slow32(a);
}

inline void Bus::write8(u32 a, u8 v) {
    ++write_count;
    const u32 region = a >> 24;
    if (region == 3) { iwram[a & 0x7FFFu] = v; return; }
    if (region == 2) { ewram[a & 0x3FFFFu] = v; return; }
    write_slow8(a, v);
}

inline void Bus::write16(u32 a, u16 v) {
    ++write_count;
    const u32 region = a >> 24;
    if (region == 3) { std::memcpy(&iwram[a & 0x7FFEu], &v, 2); return; }
    if (region == 2) { std::memcpy(&ewram[a & 0x3FFFEu], &v, 2); return; }
    write_slow16(a, v);
}

inline void Bus::write32(u32 a, u32 v) {
    ++write_count;
    const u32 region = a >> 24;
    if (region == 3) { std::memcpy(&iwram[a & 0x7FFCu], &v, 4); return; }
    if (region == 2) { std::memcpy(&ewram[a & 0x3FFFCu], &v, 4); return; }
    write_slow32(a, v);
}

// ----------------------------------------------------------------------------
class CPU {
public:
    explicit CPU(Bus& b);
    void reset(bool skip_bios = true);
    int  step();                                   // executa 1 instrução, devolve ciclos

    u32 r[16] = {};                                // r15 = endereço da PRÓXIMA instrução durante a execução
    u32 cpsr = 0x1F;
    Bus& bus;

private:
    bool thumb() const { return cpsr & 0x20; }
    bool serialize(std::vector<u8>& out) const;
    bool deserialize(const u8* data, size_t len, size_t& pos);
    friend class GBA;
    u32  get(int i) const { return i == 15 ? r[15] + (thumb() ? 2 : 4) : r[i]; }
    void set_pc(u32 v) { r[15] = v & (thumb() ? ~1u : ~3u); }
    bool check_cond(u32 c) const;
    void set_nz(u32 v);
    void set_c(bool c) { cpsr = (cpsr & ~(1u << 29)) | ((u32)c << 29); }
    bool flag_c() const { return (cpsr >> 29) & 1; }
    u32  alu_add(u32 a, u32 b, u32 c, bool s);
    u32  shift(u32 type, u32 v, u32 amt, bool& c, bool imm);
    void bx(u32 t);

    static int bank_of(u32 mode);
    void switch_mode(u32 mode);
    u32& user_reg(int i);
    u32  cur_spsr() const;
    void restore_spsr();
    void msr(u32 op, u32 val);
    void enter_exception(u32 mode, u32 vector, u32 ret);
    void do_swi(u32 n);
    bool swi_hle(u32 n);

    void exec_arm(u32 op);
    void exec_thumb(u16 op);
    void data_proc(u32 op);
    void psr_transfer(u32 op);
    void mul(u32 op);
    void mul_long(u32 op);
    void swp(u32 op);
    void halfword_transfer(u32 op);
    void single_transfer(u32 op);
    void block_transfer(u32 op);
    void undefined();

    u32 bank_sp_[6] = {}, bank_lr_[6] = {}, spsr_[6] = {};
    u32 fiq_hi_[5] = {}, usr_hi_[5] = {};
    // Detector de laço ocioso: o jogo fica num laço curto só lendo memória (esperando a VBlank ou uma
    // IRQ mudar uma variável). Se uma volta inteira do laço não escreveu nada e terminou com os mesmos
    // registradores da volta anterior, a próxima volta vai fazer exatamente a mesma coisa até o hardware
    // mudar algo, o que só acontece no próximo evento (linha, timer, IRQ). Então o emulador pula direto
    // para esse evento em vez de interpretar milhares de voltas iguais.
    struct IdleSnap { u32 target = 0; u32 wc = 0; u32 cpsr = 0; u32 regs[15] = {}; bool valid = false; } idle_snap_;
    bool idle_ = false;
    bool idle_enabled = true;   // opção "Otimizar Idle-Loop GBA"
    void note_backward_branch(u32 from, u32 target) {
        if (!idle_enabled || target >= from || from - target > 64) return;
        IdleSnap& s = idle_snap_;
        if (s.valid && s.target == target && s.wc == bus.write_count && s.cpsr == cpsr &&
            std::memcmp(s.regs, r, sizeof(s.regs)) == 0) {
            if (!bus.irq_pending()) idle_ = true;   // com IRQ pendente, a interrupção vem primeiro
            return;
        }
        s.target = target; s.wc = bus.write_count; s.cpsr = cpsr;
        std::memcpy(s.regs, r, sizeof(s.regs));
        s.valid = true;
    }
    u16 wait_mask_ = 0;                            // IntrWait / VBlankIntrWait (HLE)
    u32 wait_pc_ = 0;
    int cycles_ = 1;

    using ArmHandler = void (*)(CPU&, u32);
    using ThumbHandler = void (*)(CPU&, u16);
    static ArmHandler arm_lut_[4096];
    static ThumbHandler thumb_lut_[1024];
    static bool tables_init_;
    static void init_tables();

    static void arm_bx(CPU& c, u32 op);
    static void arm_mul(CPU& c, u32 op);
    static void arm_mull(CPU& c, u32 op);
    static void arm_swp(CPU& c, u32 op);
    static void arm_half(CPU& c, u32 op);
    static void arm_dp(CPU& c, u32 op);
    static void arm_ldst(CPU& c, u32 op);
    static void arm_ldm(CPU& c, u32 op);
    static void arm_b(CPU& c, u32 op);
    static void arm_swi(CPU& c, u32 op);
    static void arm_und(CPU& c, u32 op);

    static void th_shift(CPU& c, u16 op);
    static void th_addsub(CPU& c, u16 op);
    static void th_imm8(CPU& c, u16 op);
    static void th_alu(CPU& c, u16 op);
    static void th_hireg(CPU& c, u16 op);
    static void th_ldrpc(CPU& c, u16 op);
    static void th_ldst_reg(CPU& c, u16 op);
    static void th_ldst_imm(CPU& c, u16 op);
    static void th_ldsth_sp(CPU& c, u16 op);
    static void th_add_pcsp(CPU& c, u16 op);
    static void th_sp_pushpop(CPU& c, u16 op);
    static void th_ldm(CPU& c, u16 op);
    static void th_bcond_swi(CPU& c, u16 op);
    static void th_b_bl(CPU& c, u16 op);
    static void th_und(CPU& c, u16 op);
};

// ----------------------------------------------------------------------------
class GBA {
public:
    GBA();
    bool load_rom_file(const std::string& path);
    bool load_bios_file(const std::string& path);
    bool load_rom(std::vector<u8> data) { return bus.load_rom(std::move(data)); }
    void reset();
    void run_frame(AudioEngine* audio = nullptr, bool mute = false, float vol = 1.0f, int ffMul = 1, bool skipRender = false);
    int  pull_audio(int16_t* stereo, int frames, int out_sample_rate = 48000);
    void set_keys(u16 pressed_mask) { bus.keyinput = (u16)(~pressed_mask & 0x3FF); }
    void set_audio_filter(int mode) { audio_filter_ = mode; } // 0=Nítido 8kHz, 1=Suave 4.5kHz, 2=Puro
    void set_cheats(const std::vector<std::string>& codes);
    // Correção de cor LCD aplicada na tabela de cores (vale a partir do próximo quadro). Pode ser chamada de outra thread.
    void set_lcd_color(bool on) { lcd_req_.store(on, std::memory_order_relaxed); }
    void set_idle_loop(bool on) { cpu.idle_enabled = on; }
    const u32* framebuffer() const { return fb_.data(); }   // 240x160, ARGB8888
    std::vector<u8> save_state() const;
    void save_state_into(std::vector<u8>& out) const;
    bool load_state(const u8* data, size_t len);

    Bus bus;
    CPU cpu;

private:
    bool load_state_raw(const u8* data, size_t len);
    void poll_color_mode();
    void advance_video(int cycles, bool skipRender);
    void render_scanline(int y);
    void draw_text_bg(int bg, int y, u32* out, u8* prio, u8* layer, u32* under_col, u8* under_prio, u8* under_layer, u8 bg_prio, const u8* win_mask);
    void draw_affine_bg(int bg, int y, u32* out, u8* prio, u8* layer, u32* under_col, u8* under_prio, u8* under_layer, u8 bg_prio, const u8* win_mask);
    void draw_sprites(int y, u32* out, u8* prio, u8* obj_semi, u8* obj_win, u8* obj_has, const u8* win_mask, bool check_win);

    static constexpr int kApuRingSize = 4096;
    static constexpr int kApuRingMask = kApuRingSize - 1;
    std::array<u32, kScreenW * kScreenH> fb_{};
    std::array<u32, 32768> rgb555_lut_{};
    std::atomic<bool> lcd_req_{false};
    bool lcd_on_ = false;
    void build_color_lut();
    std::array<int16_t, kApuRingSize * 2> apu_ring_{};
    u32 apu_wr_ = 0, apu_rd_ = 0;
    int apu_cyc_acc_ = 0;
    float apu_prev_l_ = 0.0f, apu_prev_r_ = 0.0f;
    float apu_curr_l_ = 0.0f, apu_curr_r_ = 0.0f;
    float apu_lp_l_ = 0.0f, apu_lp_r_ = 0.0f;
    float apu_bq_z1_l_ = 0.0f, apu_bq_z2_l_ = 0.0f;
    float apu_bq_z1_r_ = 0.0f, apu_bq_z2_r_ = 0.0f;
    double resamp_pos_ = 0.0;
    double pull_pos_ = 0.0;
    int16_t pull_prev_l_ = 0, pull_prev_r_ = 0;
    float dc_in_l_ = 0.0f, dc_in_r_ = 0.0f, dc_out_l_ = 0.0f, dc_out_r_ = 0.0f;
    int audio_filter_ = 0;
    int line_cycles_ = 0, vcount_ = 0, frame_cycles_ = 0;
    bool in_hblank_ = false;

    struct GbaCheat {
        u8 kind = 0; // 0=w8, 1=w16, 2=w32, 3=rom16, 4=cond_eq16, 5=cond_ne16, 6=nop
        u32 addr = 0;
        u32 val = 0;
    };
    std::vector<GbaCheat> cheats_;
    void apply_cheats();
};

}  // namespace gba
