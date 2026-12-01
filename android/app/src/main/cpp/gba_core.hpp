#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
#include <array>
#include <string>

class AudioEngine;

class GbaCore {
public:
    GbaCore();
    ~GbaCore() = default;

    bool loadRom(const uint8_t* data, size_t size);
    void reset();
    void runFrame(bool skipRender, AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQ);

    // Bitmask: bits 0..9 = A, B, Select, Start, Right, Left, Up, Down, R, L (active-high or active-low handled inside)
    void setInput(uint16_t keyMaskActiveHigh);

    const uint32_t* framebuffer() const { return fb_.data(); }
    static constexpr int kWidth = 240;
    static constexpr int kHeight = 160;

    bool isSaveDirty() const { return saveDirty_; }
    void clearSaveDirty() { saveDirty_ = false; }
    const uint8_t* getSaveData() const { return saveMem_.data(); }
    size_t getSaveSize() const { return saveMem_.size(); }
    void setSaveData(const uint8_t* data, size_t size);

    std::vector<uint8_t> saveState() const;
    bool loadState(const uint8_t* data, size_t size);

    int getSaveType() const { return static_cast<int>(saveType_); }
    uint32_t getRomSize() const { return static_cast<uint32_t>(rom_.size()); }

private:
    enum class SaveType : uint8_t { None = 0, Sram32K = 1, Flash64K = 2, Flash128K = 3, Eeprom512 = 4, Eeprom8K = 5 };
    enum class CpuMode : uint32_t {
        USR = 0x10, FIQ = 0x11, IRQ = 0x12, SVC = 0x13, ABT = 0x17, UND = 0x1B, SYS = 0x1F
    };

    // CPU State
    uint32_t r_[16]{};
    uint32_t cpsr_ = 0x1F;
    uint32_t spsr_ = 0;
    // Banked registers: [0]=USR/SYS, [1]=FIQ, [2]=IRQ, [3]=SVC, [4]=ABT, [5]=UND
    uint32_t bankR13_[6]{};
    uint32_t bankR14_[6]{};
    uint32_t bankSpsr_[6]{};
    uint32_t fiqR8_12_[5]{};
    uint32_t usrR8_12_[5]{};

    bool halted_ = false;
    bool intrWaitWaiting_ = false;
    bool ime_ = false;
    uint16_t ie_ = 0;
    uint16_t if_ = 0;
    uint16_t keyInput_ = 0x03FF; // active-low in GBA REG_KEYINPUT

    // Memory
    std::vector<uint8_t> rom_;
    std::array<uint8_t, 256 * 1024> ewram_{};
    std::array<uint8_t, 32 * 1024> iwram_{};
    std::array<uint8_t, 1024> pal_{};
    std::array<uint8_t, 96 * 1024> vram_{};
    std::array<uint8_t, 1024> oam_{};
    std::array<uint8_t, 1024> io_{};
    std::vector<uint8_t> saveMem_;
    SaveType saveType_ = SaveType::Sram32K;
    bool saveDirty_ = false;

    // Flash state
    uint8_t flashState_ = 0;
    uint8_t flashBank_ = 0;
    bool flashIdMode_ = false;

    // EEPROM state
    uint8_t eepromState_ = 0;
    uint64_t eepromShift_ = 0;
    int eepromBits_ = 0;
    uint16_t eepromAddr_ = 0;
    uint64_t eepromReadBuf_ = 0;
    int eepromReadBits_ = 0;

    // PPU / Framebuffer
    std::array<uint32_t, kWidth * kHeight> fb_{};
    std::array<uint32_t, 32768> rgb555Lut_{};
    uint16_t vcount_ = 0;
    int32_t bg2RefX_ = 0, bg2RefY_ = 0;
    int32_t bg3RefX_ = 0, bg3RefY_ = 0;

    // Timers (4)
    uint16_t tmReload_[4]{};
    uint16_t tmCnt_[4]{};
    uint32_t tmAcc_[4]{};
    uint16_t tmVal_[4]{};

    // DMA (4)
    uint32_t dmaSrc_[4]{};
    uint32_t dmaDst_[4]{};
    uint32_t dmaCntVal_[4]{};
    uint16_t dmaCtrl_[4]{};
    uint32_t dmaIntSrc_[4]{};
    uint32_t dmaIntDst_[4]{};
    uint32_t dmaIntCnt_[4]{};

    // Direct Sound FIFOs (A & B)
    int8_t fifoA_[32]{};
    int8_t fifoB_[32]{};
    uint8_t fifoARd_ = 0, fifoAWr_ = 0, fifoACnt_ = 0;
    uint8_t fifoBRd_ = 0, fifoBWr_ = 0, fifoBCnt_ = 0;
    int8_t dsSampleA_ = 0, dsSampleB_ = 0;
    float audioAccum_ = 0.0f;
    std::vector<float> audioBuf_;

    // Helpers
    void detectSaveType();
    static int modeIndex(uint32_t m);
    void switchMode(uint32_t newMode);
    void raiseIrq(uint16_t bit);
    void checkIrq();

    // Fast Memory Bus
    uint8_t r8(uint32_t addr);
    uint16_t r16(uint32_t addr);
    uint32_t r32(uint32_t addr);
    void w8(uint32_t addr, uint8_t val);
    void w16(uint32_t addr, uint16_t val);
    void w32(uint32_t addr, uint32_t val);

    uint16_t fetch16(uint32_t addr) const;
    uint32_t fetch32(uint32_t addr) const;

    // CPU Execution
    int stepArm();
    int stepThumb();
    bool checkCond(uint32_t cond) const;
    void execSwi(uint8_t num);
    void setNZ(uint32_t res);
    void setAddFlags(uint32_t a, uint32_t b, uint32_t res);
    void setSubFlags(uint32_t a, uint32_t b, uint32_t res);
    uint32_t barrelShift(uint32_t val, uint32_t shiftType, uint32_t amount, bool regShift, bool& carryOut);

    // DMA & Timers
    void triggerDma(int timing);
    void runDmaChannel(int ch);
    void tickTimers(int cycles);
    void onTimerOverflow(int ch);

    // PPU
    void renderScanline(int y);
    void renderBgMode012(int y, int bg, uint16_t bgcnt, uint32_t* line, uint8_t* prio, bool affine);
    void renderSprites(int y, uint32_t* line, uint8_t* prio, uint8_t* objMask);
};
