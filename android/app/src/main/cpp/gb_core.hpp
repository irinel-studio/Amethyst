#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include "audio_engine.hpp"

class GbCore {
public:
    GbCore();

    void loadRom(const uint8_t* data, size_t size, int forceModel); // 0=auto, 1=DMG, 2=CGB
    void reset();
    void runFrame(bool skipRender, AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQuality);
    static void runLinkFrame(
        GbCore& p1, GbCore& p2, int activePlayer,
        bool skipRender, AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQuality);
    void setLinkPeer(GbCore* peer) { linkPeer_ = peer; }
    void setInput(uint8_t dirsMask, uint8_t btnsMask); // 0 = pressed, 1 = released (bits 0..3)
    void setDmgPalette(int idx);
    void setCustomDmgPalette(uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3);
    void setCheats(const std::vector<std::string>& codes);
    void setAutoSave(bool enabled) { autoSave_ = enabled; }
    void setAudioFilter(int mode) { audioFilter_ = mode; } // 0=Nítido, 1=Suave, 2=Puro
    // Correção de cor LCD aplicada nas paletas (vale a partir do próximo quadro). Pode ser chamada de outra thread.
    void setLcdColor(bool on) { lcdReq_.store(on, std::memory_order_relaxed); }

    bool isEramDirty() const { return eramDirty_; }
    void clearEramDirty() { eramDirty_ = false; }
    size_t getSramSize() const;
    const uint8_t* getSramData() const { return eram_; }
    void setSramData(const uint8_t* data, size_t size);
    std::vector<uint8_t> getRtcData() const;
    void setRtcData(const uint8_t* data, size_t size);
    bool hasRtc() const;
    size_t getRomSize() const { return rom_.size(); }

    std::vector<uint8_t> saveState() const;
    void saveStateInto(std::vector<uint8_t>& out) const;
    bool loadState(const uint8_t* data, size_t size);

    const uint32_t* framebuffer() const { return fb_; }
    bool consumeFrameDirty() { bool d = frameDirty_; frameDirty_ = false; return d; }
    bool isCgb() const { return cgb_; }
    int getMbc() const { return mbc_; }

private:
    struct AudioFrameParams {
        bool active = false;
        bool lowQ = false;
        float vol = 1.0f;
        int32_t cpsFx = 95 << 16;   // ciclos por amostra de som, em ponto fixo 16.16 (soma exata)
        float invS1 = 0.0f;
        float invS2 = 0.0f;
        float invS3 = 0.0f;
    };

    const uint8_t* readPage_[16]{};
    uint8_t* writePage_[16]{};
    float invPeriod_[2048]{};
    bool frameDirty_ = true;
    std::vector<uint8_t> rom_;
    size_t romMask_ = 0x7FFF;
    int mbc_ = 0;
    int bank_ = 1;
    size_t bankOff_ = 0x4000;
    int rab_ = 0;
    size_t rabOff_ = 0;
    bool ren_ = false;
    int b1_ = 1;
    int b2_ = 0;
    int mode_ = 0;
    size_t bank0Off_ = 0;   // MBC1 modo 1 em ROMs de 1 MB+: banco mapeado em 0000-3FFF
    bool rumble_ = false;   // MBC5 com motor de vibração (bit 3 do banco de RAM é o motor)
    bool huc1Ir_ = false;   // HuC1 em modo infravermelho
    bool eramDirty_ = false;
    bool autoSave_ = true;

    struct CheatCode {
        bool isShark = false;
        bool hasCmp = false;
        uint16_t addr = 0;
        uint8_t val = 0;
        uint8_t cmp = 0;
    };

    std::vector<CheatCode> cheats_;
    bool hasRomCheats_ = false;

    GbCore* linkPeer_ = nullptr;
    bool serialActive_ = false;
    int serialCycles_ = 0;

    uint8_t rtc_[5]{};
    uint8_t rtcLatched_[5]{};
    uint8_t rtcLatchPrev_ = 0;
    int64_t rtcLastSec_ = 0;
    int rtcTickSkip_ = 0;

    void tickRtc();
    void applySharkCheats();
    uint8_t vram_[0x4000]{};
    uint8_t wram_[0x8000]{};
    uint8_t oam_[160]{};
    uint8_t hram_[128]{};
    uint8_t eram_[0x20000]{};
    uint8_t io_[128]{};
    uint32_t fb_[160 * 144]{};
    uint8_t bgi_[160]{};
    uint8_t oamL_[10]{};

    bool cgb_ = false;
    int vbk_ = 0;
    size_t vbkOff_ = 0;
    int sb_ = 1;
    size_t sbOff_ = 0x1000;
    int dbl_ = 0;
    int spd_ = 0;
    bool hon_ = false;
    int hrem_ = 0;
    uint16_t hs_ = 0;
    uint16_t hd_ = 0;
    uint8_t bcps_ = 0;
    uint8_t ocps_ = 0;
    uint8_t bcp_[64]{};
    uint8_t ocp_[64]{};
    uint32_t bgc_[32]{};
    uint32_t obc_[32]{};
    uint32_t dmgPal_[4]{};    // paleta DMG pronta para a tela (já com a correção LCD, se ligada)
    uint32_t dmgBase_[4]{};   // paleta DMG escolhida pelo usuário
    std::atomic<bool> lcdReq_{false};
    bool lcdOn_ = false;
    uint32_t cgbColor(const uint8_t* pal, int idx) const;
    void applyColorMode();
    void pollColorMode();

    // CPU
    uint8_t r_[8]{}; // B, C, D, E, H, L, _, A
    uint8_t z_ = 0, n_ = 0, h_ = 0, c_ = 0;
    uint16_t sp_ = 0xFFFE;
    uint16_t pc_ = 0x0100;
    uint8_t ime_ = 0;
    uint8_t eiP_ = 0;
    bool halted_ = false;
    uint8_t ie_ = 0;
    uint8_t if_ = 0xE1;
    int cyc_ = 0;
    int tSync_ = 0;                 // ciclos da instrução atual já aplicados ao timer
    static constexpr int kTimerAccessLag = 0;
    uint16_t div_ = 0xABCC;
    int tacc_ = 0;
    int dot_ = 0;
    int ly_ = 0;
    int wly_ = 0;
    std::atomic<uint8_t> dirs_{15};
    std::atomic<uint8_t> btns_{15};
    // Toques rápidos (apertar e soltar em menos de 1 quadro) ficam "segurados" até o fim do quadro
    // seguinte, para o jogo conseguir ler. Bits em 1 = apertado.
    std::atomic<uint8_t> latchD_{0};
    std::atomic<uint8_t> latchB_{0};
    void beginInputFrame(uint8_t& d0, uint8_t& b0) { d0 = latchD_.load(std::memory_order_relaxed); b0 = latchB_.load(std::memory_order_relaxed); }
    void endInputFrame(uint8_t d0, uint8_t b0) { latchD_.fetch_and(static_cast<uint8_t>(~d0), std::memory_order_relaxed); latchB_.fetch_and(static_cast<uint8_t>(~b0), std::memory_order_relaxed); }

    // APU
    struct ApuState {
        uint8_t on[4]{0, 0, 0, 0};
        int len[4]{0, 0, 0, 0};
        int vol[4]{0, 0, 0, 0};
        int envT[4]{0, 0, 0, 0};
        float ph[4]{0, 0, 0, 0};
        int sf = 0;
        int swT = 0;
        int swOn = 0;
        uint16_t lf = 0x7FFF;
        int fs = 0;
        int fc = 0;
        uint8_t pw = 1;
    } apu_;
    int32_t ak_ = 0;   // acumulador de ciclos até a próxima amostra de som (16.16)
    float hp0_ = 0.0f;
    float hp1_ = 0.0f;
    float lp0_ = 0.0f;
    float lp1_ = 0.0f;
    int audioFilter_ = 0;

    void setBank(int b);
    void updatePages();
    void updateEramPages();
    size_t ramBankOff(int b) const;
    void syncPal();
    uint8_t rb(uint16_t a) const;
    void wb(uint16_t a, uint8_t v);
    // Timer/DIV são atualizados "na hora" quando o jogo acessa FF04-FF07 no meio de uma instrução
    // (testes mem_timing do Blargg); o resto do hardware continua sendo avançado no fim da instrução.
    void syncTimer(int upTo);
    void tickTimer(int c);
    void timaInc();
    // O hardware (vídeo, som, timer) anda em lote: os ciclos das instruções ficam pendentes até o próximo
    // evento (fim de linha, amostra de som, tique do timer...). Qualquer acesso a FF00-FF7F/FFFF primeiro
    // põe o hardware em dia, então o jogo sempre enxerga o mesmo estado que veria instrução a instrução.
    static bool isHwReg(uint16_t a) { return a >= 0xFF00 && (a < 0xFF80 || a == 0xFFFF); }
    void hwSync(uint16_t a) {
        flushPending();
        if ((a & 0xFFFC) == 0xFF04) syncTimer(cyc_ - kTimerAccessLag);
    }
    uint8_t rd(uint16_t a) { cyc_ += 4; if (__builtin_expect(isHwReg(a), 0)) hwSync(a); return rb(a); }
    void wr(uint16_t a, uint8_t v) {
        cyc_ += 4;
        if (__builtin_expect(isHwReg(a), 0)) { hwSync(a); wb(a, v); budget_ = 0; return; }
        wb(a, v);
    }
    uint16_t hl() const { return (static_cast<uint16_t>(r_[4]) << 8) | r_[5]; }
    uint8_t g(int i) { return i == 6 ? rd(hl()) : r_[i]; }
    void s(int i, uint8_t v) { if (i == 6) wr(hl(), v); else r_[i] = v; }
    uint16_t g16(int p) const;
    void s16(int p, uint16_t v);
    uint8_t getF() const { return (z_ << 7) | (n_ << 6) | (h_ << 5) | (c_ << 4); }
    void setF(uint8_t f) { z_ = (f >> 7) & 1; n_ = (f >> 6) & 1; h_ = (f >> 5) & 1; c_ = (f >> 4) & 1; }
    uint8_t f8();
    uint16_t f16() { uint8_t lo = f8(); return lo | (static_cast<uint16_t>(f8()) << 8); }
    void push(uint16_t v);
    uint16_t pop();
    bool cc(int i) const;
    void alu(int o, uint8_t v);
    void cb();
    int step();
    void hcopy(int n);
    void lineDMG(int y);
    void lineCGB(int y);
    AudioFrameParams buildAudioParams(AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQuality) const;
    int runSlice(int targetCycles, bool skipRender, AudioEngine* audio, const AudioFrameParams& ap);
    void adv(int c, int timerCycles);
    int calcBudget() const;
    void flushPending() {
        if (pend_ > 0) {
            adv(pend_, pendT_);
            pend_ = 0;
            pendT_ = 0;
            budget_ = calcBudget();
        }
    }
    // Lote de ciclos ainda não aplicados ao hardware (veja rd/wr) e o parâmetro do quadro atual.
    int hdmaStall_ = 0;   // ciclos em que a CPU fica parada pelo HDMA do GBC
    int takeHdmaStall() { const int c = hdmaStall_; hdmaStall_ = 0; tSync_ = 0; return c; }
    int pend_ = 0;
    int pendT_ = 0;
    int budget_ = 0;
    bool curSkip_ = false;
    AudioEngine* curAudio_ = nullptr;
    AudioFrameParams curAp_{};
    int swCalc();
    void trig(int c);
    void apuW(uint16_t a, uint8_t v);
    void seq();
    void gen(AudioEngine* audio, const AudioFrameParams& ap);
};
