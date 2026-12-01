#include "gba_core.hpp"
#include "audio_engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(__GNUC__) || defined(__clang__)
#define GBA_LIKELY(x)   __builtin_expect(!!(x), 1)
#define GBA_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define GBA_LIKELY(x)   (x)
#define GBA_UNLIKELY(x) (x)
#endif

namespace {

inline uint16_t rd16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
inline uint32_t rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
inline void wr16(uint8_t* p, uint16_t v) {
    std::memcpy(p, &v, 2);
}
inline void wr32(uint8_t* p, uint32_t v) {
    std::memcpy(p, &v, 4);
}
inline uint32_t ror32(uint32_t v, uint32_t n) {
    n &= 31u;
    return n ? ((v >> n) | (v << (32u - n))) : v;
}

constexpr uint32_t kCpsrN = 1u << 31;
constexpr uint32_t kCpsrZ = 1u << 30;
constexpr uint32_t kCpsrC = 1u << 29;
constexpr uint32_t kCpsrV = 1u << 28;
constexpr uint32_t kCpsrI = 1u << 7;
constexpr uint32_t kCpsrT = 1u << 5;

constexpr uint16_t kIrqVBlank = 1u << 0;
constexpr uint16_t kIrqHBlank = 1u << 1;
constexpr uint16_t kIrqVCount = 1u << 2;
constexpr uint16_t kIrqTimer0 = 1u << 3;
constexpr uint16_t kIrqDma0   = 1u << 8;

constexpr int kCyclesPerScanline = 1232;
constexpr int kHDrawCycles       = 960;

} // namespace

GbaCore::GbaCore() {
    for (int i = 0; i < 32768; ++i) {
        uint32_t r = (i & 31) * 255 / 31;
        uint32_t g = ((i >> 5) & 31) * 255 / 31;
        uint32_t b = ((i >> 10) & 31) * 255 / 31;
        rgb555Lut_[i] = 0xFF000000u | (b << 16) | (g << 8) | r;
    }
    reset();
}

void GbaCore::detectSaveType() {
    saveType_ = SaveType::Sram32K;
    if (rom_.size() < 256) return;
    auto hasTag = [&](const char* tag) -> bool {
        size_t len = std::strlen(tag);
        for (size_t i = 0; i + len <= rom_.size(); i += 4) {
            if (std::memcmp(rom_.data() + i, tag, len) == 0) return true;
        }
        return false;
    };
    if (hasTag("FLASH1M_V")) saveType_ = SaveType::Flash128K;
    else if (hasTag("FLASH512_V") || hasTag("FLASH_V")) saveType_ = SaveType::Flash64K;
    else if (hasTag("EEPROM_V")) saveType_ = SaveType::Eeprom8K;
    else if (hasTag("SRAM_V")) saveType_ = SaveType::Sram32K;

    size_t sz = 32 * 1024;
    if (saveType_ == SaveType::Flash128K) sz = 128 * 1024;
    else if (saveType_ == SaveType::Flash64K) sz = 64 * 1024;
    else if (saveType_ == SaveType::Eeprom8K) sz = 8 * 1024;
    else if (saveType_ == SaveType::Eeprom512) sz = 512;
    saveMem_.assign(sz, 0xFF);
}

bool GbaCore::loadRom(const uint8_t* data, size_t size) {
    if (!data || size < 192) return false;
    rom_.assign(data, data + size);
    // Pad ROM to 4-byte boundary for safe aligned 32-bit fetches
    while (rom_.size() & 3u) rom_.push_back(0);
    detectSaveType();
    reset();
    return true;
}

void GbaCore::reset() {
    ewram_.fill(0);
    iwram_.fill(0);
    pal_.fill(0);
    vram_.fill(0);
    oam_.fill(0);
    io_.fill(0);
    fb_.fill(0xFF000000u);

    std::memset(r_, 0, sizeof(r_));
    std::memset(bankR13_, 0, sizeof(bankR13_));
    std::memset(bankR14_, 0, sizeof(bankR14_));
    std::memset(bankSpsr_, 0, sizeof(bankSpsr_));
    std::memset(fiqR8_12_, 0, sizeof(fiqR8_12_));
    std::memset(usrR8_12_, 0, sizeof(usrR8_12_));

    // HLE BIOS boot state: start directly at ROM entry 0x08000000 in SYS mode
    cpsr_ = static_cast<uint32_t>(CpuMode::SYS);
    spsr_ = 0;
    r_[13] = 0x03007F00u;
    bankR13_[0] = 0x03007F00u;
    bankR13_[2] = 0x03007FA0u; // IRQ SP
    bankR13_[3] = 0x03007FE0u; // SVC SP
    r_[15] = 0x08000000u;

    halted_ = false;
    intrWaitWaiting_ = false;
    ime_ = false;
    ie_ = 0;
    if_ = 0;
    keyInput_ = 0x03FF;
    vcount_ = 0;
    bg2RefX_ = bg2RefY_ = 0;
    bg3RefX_ = bg3RefY_ = 0;

    std::memset(tmReload_, 0, sizeof(tmReload_));
    std::memset(tmCnt_, 0, sizeof(tmCnt_));
    std::memset(tmAcc_, 0, sizeof(tmAcc_));
    std::memset(tmVal_, 0, sizeof(tmVal_));

    std::memset(dmaSrc_, 0, sizeof(dmaSrc_));
    std::memset(dmaDst_, 0, sizeof(dmaDst_));
    std::memset(dmaCntVal_, 0, sizeof(dmaCntVal_));
    std::memset(dmaCtrl_, 0, sizeof(dmaCtrl_));
    std::memset(dmaIntSrc_, 0, sizeof(dmaIntSrc_));
    std::memset(dmaIntDst_, 0, sizeof(dmaIntDst_));
    std::memset(dmaIntCnt_, 0, sizeof(dmaIntCnt_));

    fifoARd_ = fifoAWr_ = fifoACnt_ = 0;
    fifoBRd_ = fifoBWr_ = fifoBCnt_ = 0;
    dsSampleA_ = dsSampleB_ = 0;
    audioAccum_ = 0.0f;

    flashState_ = 0;
    flashBank_ = 0;
    flashIdMode_ = false;
    eepromState_ = 0;
    eepromShift_ = 0;
    eepromBits_ = 0;
    eepromReadBuf_ = 0;
    eepromReadBits_ = 0;
    saveDirty_ = false;

    // Default BG2/BG3 affine identity (PA=0x100, PD=0x100)
    wr16(&io_[0x20], 0x0100);
    wr16(&io_[0x26], 0x0100);
    wr16(&io_[0x30], 0x0100);
    wr16(&io_[0x36], 0x0100);
    wr16(&io_[0x88], 0x0200); // SOUNDBIAS
}

void GbaCore::setInput(uint16_t keyMaskActiveHigh) {
    keyInput_ = static_cast<uint16_t>((~keyMaskActiveHigh) & 0x03FFu);
}

void GbaCore::setSaveData(const uint8_t* data, size_t size) {
    if (!data || size == 0) return;
    if (size > saveMem_.size()) saveMem_.resize(size);
    std::memcpy(saveMem_.data(), data, size);
    saveDirty_ = false;
}

int GbaCore::modeIndex(uint32_t m) {
    switch (m & 0x1Fu) {
        case 0x11: return 1; // FIQ
        case 0x12: return 2; // IRQ
        case 0x13: return 3; // SVC
        case 0x17: return 4; // ABT
        case 0x1B: return 5; // UND
        default:   return 0; // USR / SYS
    }
}

void GbaCore::switchMode(uint32_t newMode) {
    uint32_t oldMode = cpsr_ & 0x1Fu;
    newMode &= 0x1Fu;
    if (oldMode == newMode) return;

    int oldIdx = modeIndex(oldMode);
    int newIdx = modeIndex(newMode);

    if (oldIdx != newIdx) {
        bankR13_[oldIdx] = r_[13];
        bankR14_[oldIdx] = r_[14];
        if (oldIdx != 0) bankSpsr_[oldIdx] = spsr_;

        if (oldIdx == 1) {
            for (int i = 0; i < 5; ++i) {
                fiqR8_12_[i] = r_[8 + i];
                r_[8 + i] = usrR8_12_[i];
            }
        } else if (newIdx == 1) {
            for (int i = 0; i < 5; ++i) {
                usrR8_12_[i] = r_[8 + i];
                r_[8 + i] = fiqR8_12_[i];
            }
        }

        r_[13] = bankR13_[newIdx];
        r_[14] = bankR14_[newIdx];
        spsr_ = (newIdx != 0) ? bankSpsr_[newIdx] : cpsr_;
    }
    cpsr_ = (cpsr_ & ~0x1Fu) | newMode;
}

void GbaCore::raiseIrq(uint16_t bit) {
    if_ |= bit;
    if (ie_ & bit) halted_ = false;
}

void GbaCore::checkIrq() {
    if (GBA_UNLIKELY(ime_ && !(cpsr_ & kCpsrI) && (ie_ & if_))) {
        halted_ = false;
        uint32_t oldCpsr = cpsr_;
        uint32_t retAddr = (cpsr_ & kCpsrT) ? (r_[15] + 4u) : (r_[15] + 4u);
        switchMode(static_cast<uint32_t>(CpuMode::IRQ));
        spsr_ = oldCpsr;
        cpsr_ = (cpsr_ & ~kCpsrT) | kCpsrI;
        r_[14] = retAddr;
        // HLE IRQ vector: jump to user IRQ handler at 0x03007FFC if set, else BIOS-like return
        uint32_t userVec = rd32(&iwram_[0x7FFC]);
        if (userVec >= 0x02000000u) {
            // Standard BIOS IRQ wrapper pushes r0-r3, r12, lr and calls [0x03007FFC]
            r_[13] -= 24;
            w32(r_[13] + 0, r_[0]);
            w32(r_[13] + 4, r_[1]);
            w32(r_[13] + 8, r_[2]);
            w32(r_[13] + 12, r_[3]);
            w32(r_[13] + 16, r_[12]);
            w32(r_[13] + 20, r_[14]);
            r_[0] = 0x04000000u;
            r_[14] = 0x00000138u; // HLE IRQ return trampoline
            if (userVec & 1u) {
                cpsr_ |= kCpsrT;
                r_[15] = userVec & ~1u;
            } else {
                r_[15] = userVec & ~3u;
            }
        } else {
            // No handler installed: return immediately
            cpsr_ = spsr_;
            switchMode(oldCpsr & 0x1Fu);
            r_[15] = retAddr - 4u;
        }
    }
}

uint16_t GbaCore::fetch16(uint32_t addr) const {
    uint32_t region = addr >> 24;
    if (GBA_LIKELY(region == 0x08u || region == 0x09u || region == 0x0Au || region == 0x0Bu || region == 0x0Cu || region == 0x0Du)) {
        uint32_t off = (addr & 0x01FFFFFFu);
        if (GBA_LIKELY(off + 2 <= rom_.size())) return rd16(rom_.data() + off);
        return 0;
    }
    if (region == 0x03u) return rd16(&iwram_[addr & 0x7FFEu]);
    if (region == 0x02u) return rd16(&ewram_[addr & 0x3FFFEu]);
    return 0;
}

uint32_t GbaCore::fetch32(uint32_t addr) const {
    uint32_t region = addr >> 24;
    if (GBA_LIKELY(region == 0x08u || region == 0x09u || region == 0x0Au || region == 0x0Bu || region == 0x0Cu || region == 0x0Du)) {
        uint32_t off = (addr & 0x01FFFFFCu);
        if (GBA_LIKELY(off + 4 <= rom_.size())) return rd32(rom_.data() + off);
        return 0;
    }
    if (region == 0x03u) return rd32(&iwram_[addr & 0x7FFCu]);
    if (region == 0x02u) return rd32(&ewram_[addr & 0x3FFFCu]);
    return 0;
}

uint8_t GbaCore::r8(uint32_t addr) {
    switch (addr >> 24) {
        case 0x02: return ewram_[addr & 0x3FFFFu];
        case 0x03: return iwram_[addr & 0x7FFFu];
        case 0x04: {
            uint32_t reg = addr & 0x3FFu;
            if (reg == 0x004) return static_cast<uint8_t>((rd16(&io_[0x04]) & ~7u) | ((vcount_ >= 160 && vcount_ < 227) ? 1 : 0));
            if (reg == 0x006) return static_cast<uint8_t>(vcount_);
            if (reg == 0x130) return static_cast<uint8_t>(keyInput_ & 0xFFu);
            if (reg == 0x131) return static_cast<uint8_t>(keyInput_ >> 8);
            if (reg == 0x200) return static_cast<uint8_t>(ie_ & 0xFFu);
            if (reg == 0x201) return static_cast<uint8_t>(ie_ >> 8);
            if (reg == 0x202) return static_cast<uint8_t>(if_ & 0xFFu);
            if (reg == 0x203) return static_cast<uint8_t>(if_ >> 8);
            if (reg == 0x208) return ime_ ? 1 : 0;
            return io_[reg];
        }
        case 0x05: return pal_[addr & 0x3FFu];
        case 0x06: {
            uint32_t off = addr & 0x1FFFFu;
            if (off >= 0x18000u) off -= 0x8000u;
            return vram_[off];
        }
        case 0x07: return oam_[addr & 0x3FFu];
        case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: {
            uint32_t off = addr & 0x01FFFFFFu;
            return (off < rom_.size()) ? rom_[off] : static_cast<uint8_t>((addr >> 1) & 0xFFu);
        }
        case 0x0E: case 0x0F: {
            uint32_t off = addr & 0xFFFFu;
            if (saveType_ == SaveType::Flash64K || saveType_ == SaveType::Flash128K) {
                if (flashIdMode_ && off < 2) {
                    if (saveType_ == SaveType::Flash128K) return (off == 0) ? 0x62 : 0x13; // Sanyo 128K
                    return (off == 0) ? 0x32 : 0x1B; // Panasonic 64K
                }
                uint32_t full = (static_cast<uint32_t>(flashBank_) << 16) | off;
                return (full < saveMem_.size()) ? saveMem_[full] : 0xFF;
            }
            if (saveType_ == SaveType::Sram32K && !saveMem_.empty()) {
                return saveMem_[off & 0x7FFFu];
            }
            return 0xFF;
        }
        default: return 0;
    }
}

uint16_t GbaCore::r16(uint32_t addr) {
    addr &= ~1u;
    switch (addr >> 24) {
        case 0x00: return static_cast<uint16_t>((addr & 2u) ? 0xE129u : 0xF000u);
        case 0x02: return rd16(&ewram_[addr & 0x3FFFEu]);
        case 0x03: return rd16(&iwram_[addr & 0x7FFEu]);
        case 0x04: {
            uint32_t reg = addr & 0x3FEu;
            if (reg == 0x004) {
                return rd16(&io_[0x04]);
            }
            if (reg == 0x006) return vcount_;
            if (reg >= 0x100 && reg <= 0x10C && (reg & 2u) == 0) {
                return tmVal_[(reg - 0x100) >> 2];
            }
            if (reg == 0x130) return keyInput_;
            if (reg == 0x200) return ie_;
            if (reg == 0x202) return if_;
            if (reg == 0x208) return ime_ ? 1 : 0;
            return rd16(&io_[reg]);
        }
        case 0x05: return rd16(&pal_[addr & 0x3FEu]);
        case 0x06: {
            uint32_t off = addr & 0x1FFFEu;
            if (off >= 0x18000u) off -= 0x8000u;
            return rd16(&vram_[off]);
        }
        case 0x07: return rd16(&oam_[addr & 0x3FEu]);
        case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: {
            uint32_t off = addr & 0x01FFFFFEu;
            return (off + 2 <= rom_.size()) ? rd16(rom_.data() + off) : 0;
        }
        case 0x0D: {
            if ((saveType_ == SaveType::Eeprom8K || saveType_ == SaveType::Eeprom512) &&
                (rom_.size() <= 0x01000000u || addr >= 0x0DFFFF00u)) {
                if (eepromReadBits_ > 0) {
                    --eepromReadBits_;
                    if (eepromReadBits_ >= 64) return 0; // 4 dummy 0 bits
                    uint16_t bit = static_cast<uint16_t>((eepromReadBuf_ >> eepromReadBits_) & 1u);
                    return bit;
                }
                return 1; // Ready
            }
            uint32_t off = addr & 0x01FFFFFEu;
            return (off + 2 <= rom_.size()) ? rd16(rom_.data() + off) : 0;
        }
        case 0x0E: case 0x0F: {
            uint16_t v = r8(addr);
            return static_cast<uint16_t>(v | (v << 8));
        }
        default: return 0;
    }
}

uint32_t GbaCore::r32(uint32_t addr) {
    addr &= ~3u;
    switch (addr >> 24) {
        case 0x02: return rd32(&ewram_[addr & 0x3FFFCu]);
        case 0x03: return rd32(&iwram_[addr & 0x7FFCu]);
        case 0x04: return static_cast<uint32_t>(r16(addr)) | (static_cast<uint32_t>(r16(addr + 2)) << 16);
        case 0x05: return rd32(&pal_[addr & 0x3FCu]);
        case 0x06: {
            uint32_t off = addr & 0x1FFFCu;
            if (off >= 0x18000u) off -= 0x8000u;
            return rd32(&vram_[off]);
        }
        case 0x07: return rd32(&oam_[addr & 0x3FCu]);
        case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: {
            uint32_t off = addr & 0x01FFFFFCu;
            return (off + 4 <= rom_.size()) ? rd32(rom_.data() + off) : 0;
        }
        case 0x0E: case 0x0F: {
            uint32_t v = r8(addr);
            return v * 0x01010101u;
        }
        default: return 0;
    }
}

void GbaCore::w8(uint32_t addr, uint8_t val) {
    switch (addr >> 24) {
        case 0x02: ewram_[addr & 0x3FFFFu] = val; return;
        case 0x03: iwram_[addr & 0x7FFFu] = val; return;
        case 0x04: {
            uint32_t reg = addr & 0x3FFu;
            if (reg == 0x301) { // HALTCNT
                halted_ = true;
                return;
            }
            if (reg == 0x200) { ie_ = (ie_ & 0xFF00u) | val; return; }
            if (reg == 0x201) { ie_ = (ie_ & 0x00FFu) | static_cast<uint16_t>(val << 8); return; }
            if (reg == 0x202) { if_ &= ~static_cast<uint16_t>(val); return; }
            if (reg == 0x203) { if_ &= ~static_cast<uint16_t>(val << 8); return; }
            if (reg == 0x208) { ime_ = (val & 1u) != 0; return; }
            io_[reg] = val;
            return;
        }
        case 0x05: {
            uint32_t off = addr & 0x3FEu;
            pal_[off] = val;
            pal_[off + 1] = val;
            return;
        }
        case 0x06: {
            uint32_t off = addr & 0x1FFFEu;
            if (off >= 0x18000u) off -= 0x8000u;
            if (off < 0x10000u) {
                vram_[off] = val;
                vram_[off + 1] = val;
            }
            return;
        }
        case 0x0E: case 0x0F: {
            uint32_t off = addr & 0xFFFFu;
            if (saveType_ == SaveType::Sram32K && !saveMem_.empty()) {
                saveMem_[off & 0x7FFFu] = val;
                saveDirty_ = true;
                return;
            }
            if (saveType_ == SaveType::Flash64K || saveType_ == SaveType::Flash128K) {
                if (flashState_ == 0xA0) {
                    uint32_t full = (static_cast<uint32_t>(flashBank_) << 16) | off;
                    if (full < saveMem_.size()) {
                        saveMem_[full] = val;
                        saveDirty_ = true;
                    }
                    flashState_ = 0;
                    return;
                }
                if (flashState_ == 0xB0 && off == 0) {
                    flashBank_ = val & 1u;
                    flashState_ = 0;
                    return;
                }
                if (off == 0x5555 && val == 0xAA) { flashState_ = 1; return; }
                if (off == 0x2AAA && val == 0x55 && flashState_ == 1) { flashState_ = 2; return; }
                if (flashState_ == 2) {
                    if (off == 0x5555) {
                        if (val == 0x90) { flashIdMode_ = true; flashState_ = 0; }
                        else if (val == 0xF0) { flashIdMode_ = false; flashState_ = 0; }
                        else if (val == 0x80) { flashState_ = 3; }
                        else if (val == 0xA0) { flashState_ = 0xA0; }
                        else if (val == 0xB0) { flashState_ = 0xB0; }
                        else flashState_ = 0;
                    } else flashState_ = 0;
                    return;
                }
                if (flashState_ == 3 && off == 0x5555 && val == 0xAA) { flashState_ = 4; return; }
                if (flashState_ == 4 && off == 0x2AAA && val == 0x55) { flashState_ = 5; return; }
                if (flashState_ == 5) {
                    if (off == 0x5555 && val == 0x10) {
                        std::fill(saveMem_.begin(), saveMem_.end(), 0xFF);
                        saveDirty_ = true;
                    } else if (val == 0x30) {
                        uint32_t sec = ((static_cast<uint32_t>(flashBank_) << 16) | (off & 0xF000u));
                        if (sec + 0x1000u <= saveMem_.size()) {
                            std::fill(saveMem_.begin() + sec, saveMem_.begin() + sec + 0x1000u, 0xFF);
                            saveDirty_ = true;
                        }
                    }
                    flashState_ = 0;
                    return;
                }
                flashState_ = 0;
            }
            return;
        }
        default: return;
    }
}

void GbaCore::w16(uint32_t addr, uint16_t val) {
    addr &= ~1u;
    switch (addr >> 24) {
        case 0x02: wr16(&ewram_[addr & 0x3FFFEu], val); return;
        case 0x03: wr16(&iwram_[addr & 0x7FFEu], val); return;
        case 0x04: {
            uint32_t reg = addr & 0x3FEu;
            if (reg == 0x004) {
                wr16(&io_[0x04], static_cast<uint16_t>((val & ~7u) | (rd16(&io_[0x04]) & 7u)));
                return;
            }
            if (reg == 0x028) { wr16(&io_[reg], val); bg2RefX_ = static_cast<int32_t>(rd32(&io_[0x28]) << 4) >> 4; return; }
            if (reg == 0x02A) { wr16(&io_[reg], val); bg2RefX_ = static_cast<int32_t>(rd32(&io_[0x28]) << 4) >> 4; return; }
            if (reg == 0x02C) { wr16(&io_[reg], val); bg2RefY_ = static_cast<int32_t>(rd32(&io_[0x2C]) << 4) >> 4; return; }
            if (reg == 0x02E) { wr16(&io_[reg], val); bg2RefY_ = static_cast<int32_t>(rd32(&io_[0x2C]) << 4) >> 4; return; }
            if (reg == 0x038) { wr16(&io_[reg], val); bg3RefX_ = static_cast<int32_t>(rd32(&io_[0x38]) << 4) >> 4; return; }
            if (reg == 0x03A) { wr16(&io_[reg], val); bg3RefX_ = static_cast<int32_t>(rd32(&io_[0x38]) << 4) >> 4; return; }
            if (reg == 0x03C) { wr16(&io_[reg], val); bg3RefY_ = static_cast<int32_t>(rd32(&io_[0x3C]) << 4) >> 4; return; }
            if (reg == 0x03E) { wr16(&io_[reg], val); bg3RefY_ = static_cast<int32_t>(rd32(&io_[0x3C]) << 4) >> 4; return; }

            if (reg >= 0x0B0 && reg < 0x0E0) {
                int ch = (reg - 0x0B0) / 12;
                int sub = (reg - 0x0B0) % 12;
                wr16(&io_[reg], val);
                if (sub == 0 || sub == 2) dmaSrc_[ch] = rd32(&io_[0xB0 + ch * 12]);
                else if (sub == 4 || sub == 6) dmaDst_[ch] = rd32(&io_[0xB4 + ch * 12]);
                else if (sub == 8) dmaCntVal_[ch] = val;
                else if (sub == 10) {
                    bool wasEn = (dmaCtrl_[ch] & 0x8000u) != 0;
                    dmaCtrl_[ch] = val;
                    if (!wasEn && (val & 0x8000u)) {
                        dmaIntSrc_[ch] = dmaSrc_[ch];
                        dmaIntDst_[ch] = dmaDst_[ch];
                        dmaIntCnt_[ch] = dmaCntVal_[ch] ? dmaCntVal_[ch] : (ch == 3 ? 0x10000u : 0x4000u);
                        if (((val >> 12) & 3u) == 0) runDmaChannel(ch);
                    }
                }
                return;
            }
            if (reg >= 0x100 && reg <= 0x10E) {
                int ch = (reg - 0x100) >> 2;
                if ((reg & 2u) == 0) {
                    tmReload_[ch] = val;
                } else {
                    bool wasEn = (tmCnt_[ch] & 0x80u) != 0;
                    tmCnt_[ch] = val;
                    if (!wasEn && (val & 0x80u)) {
                        tmVal_[ch] = tmReload_[ch];
                        tmAcc_[ch] = 0;
                    }
                }
                wr16(&io_[reg], val);
                return;
            }
            if (reg == 0x200) { ie_ = val; return; }
            if (reg == 0x202) { if_ &= ~val; return; }
            if (reg == 0x208) { ime_ = (val & 1u) != 0; return; }
            if (reg == 0x300) { io_[0x301] = static_cast<uint8_t>(val >> 8); if (val & 0x8000u) halted_ = true; return; }
            wr16(&io_[reg], val);
            return;
        }
        case 0x05: wr16(&pal_[addr & 0x3FEu], val); return;
        case 0x06: {
            uint32_t off = addr & 0x1FFFEu;
            if (off >= 0x18000u) off -= 0x8000u;
            wr16(&vram_[off], val);
            return;
        }
        case 0x07: wr16(&oam_[addr & 0x3FEu], val); return;
        case 0x0D: {
            if ((saveType_ == SaveType::Eeprom8K || saveType_ == SaveType::Eeprom512) &&
                (rom_.size() <= 0x01000000u || addr >= 0x0DFFFF00u)) {
                // Serial EEPROM bitstream (bit 0)
                uint64_t bit = val & 1u;
                if (eepromState_ == 0) {
                    eepromShift_ = (eepromShift_ << 1) | bit;
                    ++eepromBits_;
                    if (eepromBits_ == 2) {
                        uint8_t op = static_cast<uint8_t>(eepromShift_ & 3u);
                        if (op == 2 || op == 3) {
                            eepromState_ = op;
                            eepromBits_ = 0;
                            eepromShift_ = 0;
                        } else {
                            eepromBits_ = 0;
                        }
                    }
                } else if (eepromState_ == 2 || eepromState_ == 3) {
                    int addrBits = (saveType_ == SaveType::Eeprom8K) ? 14 : 6;
                    eepromShift_ = (eepromShift_ << 1) | bit;
                    ++eepromBits_;
                    if (eepromState_ == 3 && eepromBits_ == addrBits + 1) {
                        eepromAddr_ = static_cast<uint16_t>((eepromShift_ >> 1) & ((1u << addrBits) - 1u));
                        uint32_t off = static_cast<uint32_t>(eepromAddr_) * 8u;
                        eepromReadBuf_ = 0;
                        if (off + 8 <= saveMem_.size()) {
                            for (int i = 0; i < 8; ++i) {
                                eepromReadBuf_ = (eepromReadBuf_ << 8) | saveMem_[off + i];
                            }
                        }
                        eepromReadBits_ = 68;
                        eepromState_ = 0;
                        eepromBits_ = 0;
                    } else if (eepromState_ == 2 && eepromBits_ == addrBits + 65) {
                        eepromAddr_ = static_cast<uint16_t>((eepromShift_ >> 65) & ((1u << addrBits) - 1u));
                        uint64_t data64 = eepromShift_ >> 1;
                        uint32_t off = static_cast<uint32_t>(eepromAddr_) * 8u;
                        if (off + 8 <= saveMem_.size()) {
                            for (int i = 0; i < 8; ++i) {
                                saveMem_[off + i] = static_cast<uint8_t>((data64 >> ((7 - i) * 8)) & 0xFFu);
                            }
                            saveDirty_ = true;
                        }
                        eepromState_ = 0;
                        eepromBits_ = 0;
                    }
                }
            }
            return;
        }
        case 0x0E: case 0x0F: w8(addr, static_cast<uint8_t>(val)); return;
        default: return;
    }
}

void GbaCore::w32(uint32_t addr, uint32_t val) {
    addr &= ~3u;
    switch (addr >> 24) {
        case 0x02: wr32(&ewram_[addr & 0x3FFFCu], val); return;
        case 0x03: wr32(&iwram_[addr & 0x7FFCu], val); return;
        case 0x04: {
            uint32_t reg = addr & 0x3FCu;
            if (reg == 0x0A0) { // FIFO_A
                for (int i = 0; i < 4; ++i) {
                    if (fifoACnt_ < 32) {
                        fifoA_[fifoAWr_] = static_cast<int8_t>((val >> (i * 8)) & 0xFFu);
                        fifoAWr_ = (fifoAWr_ + 1) & 31;
                        ++fifoACnt_;
                    }
                }
                return;
            }
            if (reg == 0x0A4) { // FIFO_B
                for (int i = 0; i < 4; ++i) {
                    if (fifoBCnt_ < 32) {
                        fifoB_[fifoBWr_] = static_cast<int8_t>((val >> (i * 8)) & 0xFFu);
                        fifoBWr_ = (fifoBWr_ + 1) & 31;
                        ++fifoBCnt_;
                    }
                }
                return;
            }
            w16(addr, static_cast<uint16_t>(val & 0xFFFFu));
            w16(addr + 2, static_cast<uint16_t>(val >> 16));
            return;
        }
        case 0x05: wr32(&pal_[addr & 0x3FCu], val); return;
        case 0x06: {
            uint32_t off = addr & 0x1FFFCu;
            if (off >= 0x18000u) off -= 0x8000u;
            wr32(&vram_[off], val);
            return;
        }
        case 0x07: wr32(&oam_[addr & 0x3FCu], val); return;
        case 0x0E: case 0x0F: w8(addr, static_cast<uint8_t>(val)); return;
        default: return;
    }
}

void GbaCore::runDmaChannel(int ch) {
    uint16_t ctrl = dmaCtrl_[ch];
    if (!(ctrl & 0x8000u)) return;
    bool is32 = (ctrl & 0x0400u) != 0;
    uint32_t cnt = dmaIntCnt_[ch];
    if (cnt == 0) cnt = (ch == 3) ? 0x10000u : 0x4000u;

    int dstIncMode = (ctrl >> 5) & 3;
    int srcIncMode = (ctrl >> 7) & 3;
    int step = is32 ? 4 : 2;
    int dstStep = (dstIncMode == 0 || dstIncMode == 3) ? step : (dstIncMode == 1 ? -step : 0);
    int srcStep = (srcIncMode == 0) ? step : (srcIncMode == 1 ? -step : 0);

    uint32_t s = dmaIntSrc_[ch];
    uint32_t d = dmaIntDst_[ch];
    if (is32) {
        s &= ~3u; d &= ~3u;
        for (uint32_t i = 0; i < cnt; ++i) {
            w32(d, r32(s));
            s += static_cast<uint32_t>(srcStep);
            d += static_cast<uint32_t>(dstStep);
        }
    } else {
        s &= ~1u; d &= ~1u;
        for (uint32_t i = 0; i < cnt; ++i) {
            w16(d, r16(s));
            s += static_cast<uint32_t>(srcStep);
            d += static_cast<uint32_t>(dstStep);
        }
    }
    dmaIntSrc_[ch] = s;
    dmaIntDst_[ch] = d;

    if (ctrl & 0x4000u) raiseIrq(static_cast<uint16_t>(kIrqDma0 << ch));
    if (ctrl & 0x0200u) {
        dmaIntCnt_[ch] = dmaCntVal_[ch] ? dmaCntVal_[ch] : (ch == 3 ? 0x10000u : 0x4000u);
        if (dstIncMode == 3) dmaIntDst_[ch] = dmaDst_[ch];
    } else {
        dmaCtrl_[ch] &= ~0x8000u;
        wr16(&io_[0xBA + ch * 12], dmaCtrl_[ch]);
    }
}

void GbaCore::triggerDma(int timing) {
    for (int ch = 0; ch < 4; ++ch) {
        if ((dmaCtrl_[ch] & 0x8000u) && (((dmaCtrl_[ch] >> 12) & 3u) == static_cast<uint32_t>(timing))) {
            if (timing == 3 && (ch == 1 || ch == 2)) {
                // Sound FIFO DMA transfers 4 words (16 bytes) to fixed FIFO address
                uint32_t s = dmaIntSrc_[ch] & ~3u;
                uint32_t d = dmaIntDst_[ch] & ~3u;
                for (int i = 0; i < 4; ++i) {
                    w32(d, r32(s));
                    s += 4;
                }
                dmaIntSrc_[ch] = s;
            } else {
                runDmaChannel(ch);
            }
        }
    }
}

void GbaCore::onTimerOverflow(int ch) {
    if (tmCnt_[ch] & 0x40u) raiseIrq(static_cast<uint16_t>(kIrqTimer0 << ch));
    uint16_t sndCntH = rd16(&io_[0x82]);
    if (sndCntH & 0x0B00u) { // FIFO A
        int tmA = (sndCntH >> 10) & 1;
        if (ch == tmA) {
            if (fifoACnt_ > 0) {
                dsSampleA_ = fifoA_[fifoARd_];
                fifoARd_ = (fifoARd_ + 1) & 31;
                --fifoACnt_;
            }
            if (fifoACnt_ <= 16 && (dmaCtrl_[1] & 0x8000u) && (((dmaCtrl_[1] >> 12) & 3u) == 3u)) {
                uint32_t s = dmaIntSrc_[1] & ~3u;
                for (int i = 0; i < 4; ++i) { w32(0x040000A0u, r32(s)); s += 4; }
                dmaIntSrc_[1] = s;
            }
        }
    }
    if (sndCntH & 0xB000u) { // FIFO B
        int tmB = (sndCntH >> 14) & 1;
        if (ch == tmB) {
            if (fifoBCnt_ > 0) {
                dsSampleB_ = fifoB_[fifoBRd_];
                fifoBRd_ = (fifoBRd_ + 1) & 31;
                --fifoBCnt_;
            }
            if (fifoBCnt_ <= 16 && (dmaCtrl_[2] & 0x8000u) && (((dmaCtrl_[2] >> 12) & 3u) == 3u)) {
                uint32_t s = dmaIntSrc_[2] & ~3u;
                for (int i = 0; i < 4; ++i) { w32(0x040000A4u, r32(s)); s += 4; }
                dmaIntSrc_[2] = s;
            }
        }
    }
    if (ch < 3 && (tmCnt_[ch + 1] & 0x84u) == 0x84u) {
        if (++tmVal_[ch + 1] == 0) {
            tmVal_[ch + 1] = tmReload_[ch + 1];
            onTimerOverflow(ch + 1);
        }
    }
}

void GbaCore::tickTimers(int cycles) {
    static constexpr uint32_t kShift[4] = {0, 6, 8, 10};
    for (int ch = 0; ch < 4; ++ch) {
        if ((tmCnt_[ch] & 0x80u) == 0 || (ch > 0 && (tmCnt_[ch] & 4u) != 0)) continue;
        uint32_t sh = kShift[tmCnt_[ch] & 3u];
        tmAcc_[ch] += static_cast<uint32_t>(cycles);
        uint32_t ticks = tmAcc_[ch] >> sh;
        tmAcc_[ch] &= (1u << sh) - 1u;
        if (ticks == 0) continue;
        uint32_t next = static_cast<uint32_t>(tmVal_[ch]) + ticks;
        while (next >= 0x10000u) {
            next -= (0x10000u - tmReload_[ch]);
            onTimerOverflow(ch);
        }
        tmVal_[ch] = static_cast<uint16_t>(next);
    }
}

void GbaCore::setNZ(uint32_t res) {
    cpsr_ = (cpsr_ & ~(kCpsrN | kCpsrZ)) | (res & kCpsrN) | (res == 0 ? kCpsrZ : 0u);
}

void GbaCore::setAddFlags(uint32_t a, uint32_t b, uint32_t res) {
    cpsr_ &= ~(kCpsrN | kCpsrZ | kCpsrC | kCpsrV);
    cpsr_ |= (res & kCpsrN) | (res == 0 ? kCpsrZ : 0u);
    if (res < a) cpsr_ |= kCpsrC;
    if (((~(a ^ b)) & (a ^ res)) >> 31) cpsr_ |= kCpsrV;
}

void GbaCore::setSubFlags(uint32_t a, uint32_t b, uint32_t res) {
    cpsr_ &= ~(kCpsrN | kCpsrZ | kCpsrC | kCpsrV);
    cpsr_ |= (res & kCpsrN) | (res == 0 ? kCpsrZ : 0u);
    if (a >= b) cpsr_ |= kCpsrC;
    if (((a ^ b) & (a ^ res)) >> 31) cpsr_ |= kCpsrV;
}

bool GbaCore::checkCond(uint32_t cond) const {
    bool N = (cpsr_ & kCpsrN) != 0;
    bool Z = (cpsr_ & kCpsrZ) != 0;
    bool C = (cpsr_ & kCpsrC) != 0;
    bool V = (cpsr_ & kCpsrV) != 0;
    switch (cond) {
        case 0x0: return Z;
        case 0x1: return !Z;
        case 0x2: return C;
        case 0x3: return !C;
        case 0x4: return N;
        case 0x5: return !N;
        case 0x6: return V;
        case 0x7: return !V;
        case 0x8: return C && !Z;
        case 0x9: return !C || Z;
        case 0xA: return N == V;
        case 0xB: return N != V;
        case 0xC: return !Z && (N == V);
        case 0xD: return Z || (N != V);
        case 0xE: return true;
        default:  return false;
    }
}

uint32_t GbaCore::barrelShift(uint32_t val, uint32_t st, uint32_t amt, bool regShift, bool& carryOut) {
    carryOut = (cpsr_ & kCpsrC) != 0;
    if (regShift) {
        amt &= 0xFFu;
        if (amt == 0) return val;
    }
    switch (st) {
        case 0: // LSL
            if (amt == 0) return val;
            if (amt < 32) { carryOut = ((val >> (32 - amt)) & 1u) != 0; return val << amt; }
            if (amt == 32) { carryOut = (val & 1u) != 0; return 0; }
            carryOut = false; return 0;
        case 1: // LSR
            if (!regShift && amt == 0) amt = 32;
            if (amt < 32) { carryOut = ((val >> (amt - 1)) & 1u) != 0; return val >> amt; }
            if (amt == 32) { carryOut = (val >> 31) != 0; return 0; }
            carryOut = false; return 0;
        case 2: // ASR
            if (!regShift && amt == 0) amt = 32;
            if (amt < 32) { carryOut = ((val >> (amt - 1)) & 1u) != 0; return static_cast<uint32_t>(static_cast<int32_t>(val) >> amt); }
            carryOut = (val >> 31) != 0;
            return carryOut ? 0xFFFFFFFFu : 0u;
        case 3: // ROR / RRX
            if (!regShift && amt == 0) {
                bool oldC = (cpsr_ & kCpsrC) != 0;
                carryOut = (val & 1u) != 0;
                return (val >> 1) | (oldC ? (1u << 31) : 0u);
            }
            amt &= 31u;
            if (amt == 0) { carryOut = (val >> 31) != 0; return val; }
            { uint32_t res = ror32(val, amt); carryOut = (res >> 31) != 0; return res; }
    }
    return val;
}

void GbaCore::execSwi(uint8_t num) {
    switch (num) {
        case 0x00: // SoftReset
            reset();
            return;
        case 0x01: { // RegisterRamReset
            uint32_t flags = r_[0];
            if (flags & 0x01) ewram_.fill(0);
            if (flags & 0x02) std::fill(iwram_.begin(), iwram_.end() - 0x200, 0);
            if (flags & 0x04) pal_.fill(0);
            if (flags & 0x08) vram_.fill(0);
            if (flags & 0x10) oam_.fill(0);
            return;
        }
        case 0x02: // Halt
            halted_ = true;
            return;
        case 0x04: // IntrWait
        case 0x05: { // VBlankIntrWait
            uint16_t flags = (num == 0x05) ? kIrqVBlank : static_cast<uint16_t>(r_[1]);
            bool discard = !intrWaitWaiting_ && ((num == 0x05) || (r_[0] != 0));
            uint16_t biosIf = rd16(&iwram_[0x7FF8]);
            if (discard) {
                biosIf &= ~flags;
                wr16(&iwram_[0x7FF8], biosIf);
            }
            ime_ = true;
            if ((biosIf & flags) == 0) {
                intrWaitWaiting_ = true;
                halted_ = true;
                // Rewind PC to re-check BIOS_IF after any IRQ wakes CPU
                r_[15] -= (cpsr_ & kCpsrT) ? 2u : 4u;
            } else {
                biosIf &= ~flags;
                wr16(&iwram_[0x7FF8], biosIf);
                intrWaitWaiting_ = false;
            }
            return;
        }
        case 0x06: // Div
        case 0x07: { // DivArm
            int32_t n = static_cast<int32_t>(num == 0x07 ? r_[1] : r_[0]);
            int32_t d = static_cast<int32_t>(num == 0x07 ? r_[0] : r_[1]);
            if (d != 0) {
                int32_t q = n / d;
                int32_t rem = n % d;
                r_[0] = static_cast<uint32_t>(q);
                r_[1] = static_cast<uint32_t>(rem);
                r_[3] = static_cast<uint32_t>(q < 0 ? -q : q);
            }
            return;
        }
        case 0x08: { // Sqrt
            uint32_t v = r_[0];
            r_[0] = static_cast<uint32_t>(std::sqrt(static_cast<double>(v)));
            return;
        }
        case 0x09: { // ArcTan
            double x = static_cast<int16_t>(r_[0]) / 16384.0;
            r_[0] = static_cast<uint32_t>(static_cast<int16_t>(std::atan(x) * 16384.0 / (M_PI / 2.0)));
            return;
        }
        case 0x0A: { // ArcTan2
            double x = static_cast<int16_t>(r_[0]);
            double y = static_cast<int16_t>(r_[1]);
            double a = std::atan2(y, x);
            if (a < 0) a += 2.0 * M_PI;
            r_[0] = static_cast<uint32_t>(a * 65536.0 / (2.0 * M_PI)) & 0xFFFFu;
            return;
        }
        case 0x0B: // CpuSet
        case 0x0C: { // CpuFastSet
            uint32_t src = r_[0], dst = r_[1], mode = r_[2];
            uint32_t cnt = mode & 0x1FFFFFu;
            bool fixed = (mode & (1u << 24)) != 0;
            bool is32 = (num == 0x0C) || ((mode & (1u << 26)) != 0);
            if (num == 0x0C) cnt = (cnt + 7u) & ~7u;
            if (is32) {
                uint32_t fv = fixed ? r32(src) : 0;
                for (uint32_t i = 0; i < cnt; ++i) {
                    w32(dst, fixed ? fv : r32(src));
                    dst += 4;
                    if (!fixed) src += 4;
                }
            } else {
                uint16_t fv = fixed ? r16(src) : 0;
                for (uint32_t i = 0; i < cnt; ++i) {
                    w16(dst, fixed ? fv : r16(src));
                    dst += 2;
                    if (!fixed) src += 2;
                }
            }
            return;
        }
        case 0x0D: r_[0] = 0xBAAE187Fu; return; // GetBiosChecksum
        case 0x0E: { // BgAffineSet
            uint32_t src = r_[0], dst = r_[1], cnt = r_[2];
            for (uint32_t i = 0; i < cnt; ++i) {
                int32_t cx = static_cast<int32_t>(r32(src));
                int32_t cy = static_cast<int32_t>(r32(src + 4));
                int16_t dx = static_cast<int16_t>(r16(src + 8));
                int16_t dy = static_cast<int16_t>(r16(src + 10));
                int16_t sx = static_cast<int16_t>(r16(src + 12));
                int16_t sy = static_cast<int16_t>(r16(src + 14));
                uint16_t ang = r16(src + 16);
                double rad = (ang / 65536.0) * 2.0 * M_PI;
                double cs = std::cos(rad), sn = std::sin(rad);
                int16_t pa = static_cast<int16_t>(sx * cs / 256.0 * 256.0);
                int16_t pb = static_cast<int16_t>(-sx * sn / 256.0 * 256.0);
                int16_t pc = static_cast<int16_t>(sy * sn / 256.0 * 256.0);
                int16_t pd = static_cast<int16_t>(sy * cs / 256.0 * 256.0);
                w16(dst + 0, static_cast<uint16_t>(pa));
                w16(dst + 2, static_cast<uint16_t>(pb));
                w16(dst + 4, static_cast<uint16_t>(pc));
                w16(dst + 6, static_cast<uint16_t>(pd));
                w32(dst + 8, static_cast<uint32_t>(cx - (pa * dx + pb * dy)));
                w32(dst + 12, static_cast<uint32_t>(cy - (pc * dx + pd * dy)));
                src += 20; dst += 16;
            }
            return;
        }
        case 0x0F: { // ObjAffineSet
            uint32_t src = r_[0], dst = r_[1], cnt = r_[2], off = r_[3];
            for (uint32_t i = 0; i < cnt; ++i) {
                int16_t sx = static_cast<int16_t>(r16(src));
                int16_t sy = static_cast<int16_t>(r16(src + 2));
                uint16_t ang = r16(src + 4);
                double rad = (ang / 65536.0) * 2.0 * M_PI;
                double cs = std::cos(rad), sn = std::sin(rad);
                w16(dst, static_cast<uint16_t>(static_cast<int16_t>(sx * cs))); dst += off;
                w16(dst, static_cast<uint16_t>(static_cast<int16_t>(-sx * sn))); dst += off;
                w16(dst, static_cast<uint16_t>(static_cast<int16_t>(sy * sn))); dst += off;
                w16(dst, static_cast<uint16_t>(static_cast<int16_t>(sy * cs))); dst += off;
                src += 8;
            }
            return;
        }
        case 0x10: { // BitUnPack
            uint32_t src = r_[0], dst = r_[1], info = r_[2];
            uint16_t srcLen = r16(info);
            uint8_t srcBpp = r8(info + 2);
            uint8_t dstBpp = r8(info + 3);
            uint32_t dataOff = r32(info + 4);
            bool zeroFlag = (dataOff & 0x80000000u) != 0;
            dataOff &= 0x7FFFFFFFu;
            if (srcBpp == 0 || dstBpp == 0) return;
            uint32_t outWord = 0;
            int outBit = 0;
            uint32_t srcMask = (1u << srcBpp) - 1u;
            for (uint16_t i = 0; i < srcLen; ++i) {
                uint8_t b = r8(src + i);
                for (int sb = 0; sb < 8; sb += srcBpp) {
                    uint32_t v = (b >> sb) & srcMask;
                    if (v != 0 || zeroFlag) v += dataOff;
                    outWord |= (v << outBit);
                    outBit += dstBpp;
                    if (outBit >= 32) {
                        w32(dst, outWord);
                        dst += 4;
                        outWord = 0;
                        outBit = 0;
                    }
                }
            }
            if (outBit > 0) w32(dst, outWord);
            return;
        }
        case 0x11: // LZ77UnCompWram
        case 0x12: { // LZ77UnCompVram
            uint32_t src = r_[0], dst = r_[1];
            uint32_t hdr = r32(src); src += 4;
            uint32_t rem = hdr >> 8;
            bool is16 = (num == 0x12);
            uint32_t outPos = 0;
            uint8_t halfBuf = 0;
            auto emitByte = [&](uint8_t b) {
                if (!is16) { w8(dst + outPos, b); }
                else {
                    if ((outPos & 1u) == 0) halfBuf = b;
                    else w16(dst + outPos - 1, static_cast<uint16_t>(halfBuf | (b << 8)));
                }
                ++outPos;
            };
            while (outPos < rem) {
                uint8_t flags = r8(src++);
                for (int bit = 7; bit >= 0 && outPos < rem; --bit) {
                    if (flags & (1u << bit)) {
                        uint8_t b1 = r8(src++);
                        uint8_t b2 = r8(src++);
                        uint32_t len = (b1 >> 4) + 3u;
                        uint32_t disp = (((b1 & 0x0Fu) << 8) | b2) + 1u;
                        for (uint32_t k = 0; k < len && outPos < rem; ++k) {
                            emitByte(r8(dst + outPos - disp));
                        }
                    } else {
                        emitByte(r8(src++));
                    }
                }
            }
            return;
        }
        case 0x14: // RLUnCompWram
        case 0x15: { // RLUnCompVram
            uint32_t src = r_[0], dst = r_[1];
            uint32_t hdr = r32(src); src += 4;
            uint32_t rem = hdr >> 8;
            bool is16 = (num == 0x15);
            uint32_t outPos = 0;
            uint8_t halfBuf = 0;
            auto emitByte = [&](uint8_t b) {
                if (!is16) { w8(dst + outPos, b); }
                else {
                    if ((outPos & 1u) == 0) halfBuf = b;
                    else w16(dst + outPos - 1, static_cast<uint16_t>(halfBuf | (b << 8)));
                }
                ++outPos;
            };
            while (outPos < rem) {
                uint8_t fl = r8(src++);
                if (fl & 0x80u) {
                    uint32_t len = (fl & 0x7Fu) + 3u;
                    uint8_t b = r8(src++);
                    for (uint32_t k = 0; k < len && outPos < rem; ++k) emitByte(b);
                } else {
                    uint32_t len = (fl & 0x7Fu) + 1u;
                    for (uint32_t k = 0; k < len && outPos < rem; ++k) emitByte(r8(src++));
                }
            }
            return;
        }
        default: return;
    }
}

int GbaCore::stepArm() {
    uint32_t pc = r_[15];
    if (GBA_UNLIKELY(pc == 0x00000138u)) { // HLE IRQ return trampoline
        r_[0] = r32(r_[13] + 0);
        r_[1] = r32(r_[13] + 4);
        r_[2] = r32(r_[13] + 8);
        r_[3] = r32(r_[13] + 12);
        r_[12] = r32(r_[13] + 16);
        uint32_t lr = r32(r_[13] + 20);
        r_[13] += 24;
        uint32_t nextCpsr = spsr_;
        switchMode(nextCpsr & 0x1Fu);
        cpsr_ = nextCpsr;
        r_[15] = lr - 4u;
        return 4;
    }

    uint32_t instr = fetch32(pc);
    r_[15] = pc + 4u;

    uint32_t cond = instr >> 28;
    if (cond != 0xEu && !checkCond(cond)) return 1;

    // Branch and Exchange (BX)
    if ((instr & 0x0FFFFFF0u) == 0x012FFF10u) {
        uint32_t rm = instr & 0xFu;
        uint32_t target = (rm == 15) ? (pc + 8u) : r_[rm];
        if (target & 1u) {
            cpsr_ |= kCpsrT;
            r_[15] = target & ~1u;
        } else {
            r_[15] = target & ~3u;
        }
        return 3;
    }

    // Branch / Branch with Link
    if ((instr & 0x0E000000u) == 0x0A000000u) {
        if (instr & 0x01000000u) r_[14] = pc + 4u;
        int32_t off = static_cast<int32_t>(instr << 8) >> 6;
        r_[15] = pc + 8u + static_cast<uint32_t>(off);
        return 3;
    }

    // SWI
    if ((instr & 0x0F000000u) == 0x0F000000u) {
        execSwi(static_cast<uint8_t>((instr >> 16) & 0xFFu));
        return 3;
    }

    // Multiply / Multiply-Long
    if ((instr & 0x0FC000F0u) == 0x00000090u) {
        uint32_t rd = (instr >> 16) & 0xFu, rn = (instr >> 12) & 0xFu;
        uint32_t rs = (instr >> 8) & 0xFu, rm = instr & 0xFu;
        uint32_t res = r_[rm] * r_[rs] + ((instr & (1u << 21)) ? r_[rn] : 0u);
        r_[rd] = res;
        if (instr & (1u << 20)) setNZ(res);
        return 3;
    }
    if ((instr & 0x0F8000F0u) == 0x00800090u) {
        uint32_t rdHi = (instr >> 16) & 0xFu, rdLo = (instr >> 12) & 0xFu;
        uint32_t rs = (instr >> 8) & 0xFu, rm = instr & 0xFu;
        bool sig = (instr & (1u << 22)) != 0;
        bool acc = (instr & (1u << 21)) != 0;
        uint64_t res = sig
            ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(r_[rm])) * static_cast<int64_t>(static_cast<int32_t>(r_[rs])))
            : (static_cast<uint64_t>(r_[rm]) * static_cast<uint64_t>(r_[rs]));
        if (acc) res += (static_cast<uint64_t>(r_[rdHi]) << 32) | r_[rdLo];
        r_[rdLo] = static_cast<uint32_t>(res);
        r_[rdHi] = static_cast<uint32_t>(res >> 32);
        if (instr & (1u << 20)) {
            cpsr_ = (cpsr_ & ~(kCpsrN | kCpsrZ)) | (r_[rdHi] & kCpsrN) | (res == 0 ? kCpsrZ : 0u);
        }
        return 4;
    }

    // Single Data Swap (SWP / SWPB)
    if ((instr & 0x0FB00FF0u) == 0x01000090u) {
        uint32_t rn = (instr >> 16) & 0xFu, rd = (instr >> 12) & 0xFu, rm = instr & 0xFu;
        uint32_t addr = r_[rn];
        if (instr & (1u << 22)) {
            uint8_t tmp = r8(addr);
            w8(addr, static_cast<uint8_t>(r_[rm]));
            r_[rd] = tmp;
        } else {
            uint32_t tmp = ror32(r32(addr), (addr & 3u) * 8u);
            w32(addr, r_[rm]);
            r_[rd] = tmp;
        }
        return 4;
    }

    // Halfword and Signed Data Transfer
    if ((instr & 0x0E000090u) == 0x00000090u && (instr & 0x60u) != 0) {
        bool P = (instr & (1u << 24)) != 0, U = (instr & (1u << 23)) != 0;
        bool I = (instr & (1u << 22)) != 0, W = (instr & (1u << 21)) != 0;
        bool L = (instr & (1u << 20)) != 0;
        uint32_t rn = (instr >> 16) & 0xFu, rd = (instr >> 12) & 0xFu;
        uint32_t off = I ? (((instr >> 4) & 0xF0u) | (instr & 0xFu)) : r_[instr & 0xFu];
        uint32_t base = (rn == 15) ? (pc + 8u) : r_[rn];
        uint32_t addr = P ? (U ? base + off : base - off) : base;
        uint32_t op = (instr >> 5) & 3u;
        if (L) {
            uint32_t val = 0;
            if (op == 1) val = r16(addr);
            else if (op == 2) val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(r8(addr))));
            else if (op == 3) val = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(r16(addr))));
            if (rd == 15) r_[15] = val & ~3u;
            else r_[rd] = val;
        } else {
            w16(addr, static_cast<uint16_t>((rd == 15) ? (pc + 12u) : r_[rd]));
        }
        if (!P || W) r_[rn] = U ? base + off : base - off;
        return 3;
    }

    // MRS / MSR
    if ((instr & 0x0FBF0FFFu) == 0x010F0000u) {
        uint32_t rd = (instr >> 12) & 0xFu;
        r_[rd] = (instr & (1u << 22)) ? spsr_ : cpsr_;
        return 1;
    }
    if ((instr & 0x0DB0F000u) == 0x0120F000u) {
        uint32_t val = (instr & (1u << 25))
            ? ror32(instr & 0xFFu, ((instr >> 8) & 0xFu) * 2u)
            : r_[instr & 0xFu];
        uint32_t mask = 0;
        if (instr & (1u << 16)) mask |= 0x000000FFu;
        if (instr & (1u << 17)) mask |= 0x0000FF00u;
        if (instr & (1u << 18)) mask |= 0x00FF0000u;
        if (instr & (1u << 19)) mask |= 0xFF000000u;
        if ((cpsr_ & 0x1Fu) == 0x10u) mask &= 0xFF000000u;
        if (instr & (1u << 22)) {
            spsr_ = (spsr_ & ~mask) | (val & mask);
        } else {
            if (mask & 0x1Fu) switchMode((cpsr_ & ~mask) | (val & mask));
            cpsr_ = (cpsr_ & ~mask) | (val & mask);
        }
        return 1;
    }

    // Data Processing
    if ((instr & 0x0C000000u) == 0x00000000u) {
        bool I = (instr & (1u << 25)) != 0;
        uint32_t op = (instr >> 21) & 0xFu;
        bool S = (instr & (1u << 20)) != 0;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rd = (instr >> 12) & 0xFu;

        bool regShift = !I && ((instr & 0x10u) != 0);
        uint32_t op1 = (rn == 15) ? (pc + (regShift ? 12u : 8u)) : r_[rn];
        uint32_t op2;
        bool carry = (cpsr_ & kCpsrC) != 0;

        if (I) {
            uint32_t rot = ((instr >> 8) & 0xFu) * 2u;
            op2 = ror32(instr & 0xFFu, rot);
            if (rot != 0) carry = (op2 >> 31) != 0;
        } else {
            uint32_t rm = instr & 0xFu;
            uint32_t val = (rm == 15) ? (pc + (regShift ? 12u : 8u)) : r_[rm];
            uint32_t st = (instr >> 5) & 3u;
            uint32_t amt = regShift ? r_[(instr >> 8) & 0xFu] : ((instr >> 7) & 0x1Fu);
            op2 = barrelShift(val, st, amt, regShift, carry);
        }

        uint32_t res = 0;
        bool writeRd = true;
        bool logic = false;
        switch (op) {
            case 0x0: res = op1 & op2; logic = true; break;
            case 0x1: res = op1 ^ op2; logic = true; break;
            case 0x2: res = op1 - op2; if (S) setSubFlags(op1, op2, res); break;
            case 0x3: res = op2 - op1; if (S) setSubFlags(op2, op1, res); break;
            case 0x4: res = op1 + op2; if (S) setAddFlags(op1, op2, res); break;
            case 0x5: { uint64_t t = static_cast<uint64_t>(op1) + op2 + ((cpsr_ & kCpsrC) ? 1u : 0u); res = static_cast<uint32_t>(t); if (S) { cpsr_ = (cpsr_ & ~(kCpsrN|kCpsrZ|kCpsrC|kCpsrV)) | (res & kCpsrN) | (res==0?kCpsrZ:0u) | (t>>32?kCpsrC:0u) | ((((~(op1^op2))&(op1^res))>>31)?kCpsrV:0u); } break; }
            case 0x6: { uint32_t b = op2 + ((cpsr_ & kCpsrC) ? 0u : 1u); res = op1 - b; if (S) { cpsr_ = (cpsr_ & ~(kCpsrN|kCpsrZ|kCpsrC|kCpsrV)) | (res & kCpsrN) | (res==0?kCpsrZ:0u) | (op1 >= op2 && (op1 != op2 || (cpsr_ & kCpsrC)) ? kCpsrC : 0u) | ((((op1^op2)&(op1^res))>>31)?kCpsrV:0u); } break; }
            case 0x7: { uint32_t b = op1 + ((cpsr_ & kCpsrC) ? 0u : 1u); res = op2 - b; if (S) { cpsr_ = (cpsr_ & ~(kCpsrN|kCpsrZ|kCpsrC|kCpsrV)) | (res & kCpsrN) | (res==0?kCpsrZ:0u) | (op2 >= op1 && (op2 != op1 || (cpsr_ & kCpsrC)) ? kCpsrC : 0u) | ((((op2^op1)&(op2^res))>>31)?kCpsrV:0u); } break; }
            case 0x8: res = op1 & op2; writeRd = false; logic = true; break;
            case 0x9: res = op1 ^ op2; writeRd = false; logic = true; break;
            case 0xA: res = op1 - op2; writeRd = false; if (S) setSubFlags(op1, op2, res); break;
            case 0xB: res = op1 + op2; writeRd = false; if (S) setAddFlags(op1, op2, res); break;
            case 0xC: res = op1 | op2; logic = true; break;
            case 0xD: res = op2; logic = true; break;
            case 0xE: res = op1 & ~op2; logic = true; break;
            case 0xF: res = ~op2; logic = true; break;
        }
        if (S && logic) {
            cpsr_ = (cpsr_ & ~(kCpsrN | kCpsrZ | kCpsrC)) | (res & kCpsrN) | (res == 0 ? kCpsrZ : 0u) | (carry ? kCpsrC : 0u);
        }
        if (writeRd) {
            if (rd == 15) {
                if (S) {
                    uint32_t nextCpsr = spsr_;
                    switchMode(nextCpsr & 0x1Fu);
                    cpsr_ = nextCpsr;
                }
                r_[15] = (cpsr_ & kCpsrT) ? (res & ~1u) : (res & ~3u);
            } else {
                r_[rd] = res;
            }
        }
        return regShift ? 2 : 1;
    }

    // Single Data Transfer (LDR / STR / LDRB / STRB)
    if ((instr & 0x0C000000u) == 0x04000000u) {
        bool I = (instr & (1u << 25)) != 0, P = (instr & (1u << 24)) != 0;
        bool U = (instr & (1u << 23)) != 0, B = (instr & (1u << 22)) != 0;
        bool W = (instr & (1u << 21)) != 0, L = (instr & (1u << 20)) != 0;
        uint32_t rn = (instr >> 16) & 0xFu, rd = (instr >> 12) & 0xFu;
        uint32_t off;
        if (!I) {
            off = instr & 0xFFFu;
        } else {
            bool dummyC = false;
            off = barrelShift(r_[instr & 0xFu], (instr >> 5) & 3u, (instr >> 7) & 0x1Fu, false, dummyC);
        }
        uint32_t base = (rn == 15) ? (pc + 8u) : r_[rn];
        uint32_t addr = P ? (U ? base + off : base - off) : base;
        if (L) {
            uint32_t val = B ? r8(addr) : ror32(r32(addr), (addr & 3u) * 8u);
            if (!P || W) r_[rn] = U ? base + off : base - off;
            if (rd == 15) r_[15] = val & ~3u;
            else r_[rd] = val;
        } else {
            uint32_t val = (rd == 15) ? (pc + 12u) : r_[rd];
            if (B) w8(addr, static_cast<uint8_t>(val));
            else w32(addr, val);
            if (!P || W) r_[rn] = U ? base + off : base - off;
        }
        return 3;
    }

    // Block Data Transfer (LDM / STM)
    if ((instr & 0x0E000000u) == 0x08000000u) {
        bool P = (instr & (1u << 24)) != 0, U = (instr & (1u << 23)) != 0;
        bool S = (instr & (1u << 22)) != 0, W = (instr & (1u << 21)) != 0;
        bool L = (instr & (1u << 20)) != 0;
        uint32_t rn = (instr >> 16) & 0xFu;
        uint32_t rlist = instr & 0xFFFFu;
        int cnt = __builtin_popcount(rlist);
        uint32_t base = r_[rn];
        uint32_t start = U ? (P ? base + 4u : base) : (P ? base - cnt * 4u : base - cnt * 4u + 4u);
        uint32_t finalBase = U ? (base + cnt * 4u) : (base - cnt * 4u);
        uint32_t addr = start & ~3u;
        if (L && W) r_[rn] = finalBase;
        for (int i = 0; i < 16; ++i) {
            if (rlist & (1u << i)) {
                if (L) {
                    uint32_t val = r32(addr);
                    if (i == 15) {
                        if (S) {
                            uint32_t nextCpsr = spsr_;
                            switchMode(nextCpsr & 0x1Fu);
                            cpsr_ = nextCpsr;
                        }
                        r_[15] = (cpsr_ & kCpsrT) ? (val & ~1u) : (val & ~3u);
                    } else {
                        r_[i] = val;
                    }
                } else {
                    w32(addr, (i == 15) ? (pc + 12u) : r_[i]);
                }
                addr += 4u;
            }
        }
        if (!L && W) r_[rn] = finalBase;
        return 2 + cnt;
    }

    return 1;
}

int GbaCore::stepThumb() {
    uint32_t pc = r_[15];
    uint16_t instr = fetch16(pc);
    r_[15] = pc + 2u;

    uint16_t top = instr >> 13;
    if (top == 0) { // Format 1 & 2
        uint16_t op = (instr >> 11) & 3u;
        uint32_t rd = instr & 7u, rs = (instr >> 3) & 7u;
        if (op == 3) { // Format 2: ADD/SUB
            uint32_t op2 = (instr & (1u << 10)) ? ((instr >> 6) & 7u) : r_[(instr >> 6) & 7u];
            uint32_t a = r_[rs];
            uint32_t res = (instr & (1u << 9)) ? (a - op2) : (a + op2);
            if (instr & (1u << 9)) setSubFlags(a, op2, res);
            else setAddFlags(a, op2, res);
            r_[rd] = res;
        } else { // Format 1: Move shifted reg
            uint32_t imm = (instr >> 6) & 0x1Fu;
            bool carry = (cpsr_ & kCpsrC) != 0;
            uint32_t res = barrelShift(r_[rs], op, imm, false, carry);
            cpsr_ = (cpsr_ & ~(kCpsrN | kCpsrZ | kCpsrC)) | (res & kCpsrN) | (res == 0 ? kCpsrZ : 0u) | (carry ? kCpsrC : 0u);
            r_[rd] = res;
        }
        return 1;
    }
    if (top == 1) { // Format 3: MOV/CMP/ADD/SUB imm8
        uint16_t op = (instr >> 11) & 3u;
        uint32_t rd = (instr >> 8) & 7u;
        uint32_t imm = instr & 0xFFu;
        if (op == 0) { r_[rd] = imm; setNZ(imm); }
        else if (op == 1) { setSubFlags(r_[rd], imm, r_[rd] - imm); }
        else if (op == 2) { uint32_t res = r_[rd] + imm; setAddFlags(r_[rd], imm, res); r_[rd] = res; }
        else { uint32_t res = r_[rd] - imm; setSubFlags(r_[rd], imm, res); r_[rd] = res; }
        return 1;
    }
    if (top == 2) {
        if ((instr & 0xFC00u) == 0x4000u) { // Format 4: ALU
            uint16_t op = (instr >> 6) & 0xFu;
            uint32_t rd = instr & 7u, rs = (instr >> 3) & 7u;
            uint32_t a = r_[rd], b = r_[rs];
            bool carry = (cpsr_ & kCpsrC) != 0;
            uint32_t res = a;
            switch (op) {
                case 0x0: res = a & b; setNZ(res); r_[rd] = res; break;
                case 0x1: res = a ^ b; setNZ(res); r_[rd] = res; break;
                case 0x2: res = barrelShift(a, 0, b, true, carry); cpsr_=(cpsr_&~(kCpsrN|kCpsrZ|kCpsrC))|(res&kCpsrN)|(res==0?kCpsrZ:0u)|(carry?kCpsrC:0u); r_[rd]=res; break;
                case 0x3: res = barrelShift(a, 1, b, true, carry); cpsr_=(cpsr_&~(kCpsrN|kCpsrZ|kCpsrC))|(res&kCpsrN)|(res==0?kCpsrZ:0u)|(carry?kCpsrC:0u); r_[rd]=res; break;
                case 0x4: res = barrelShift(a, 2, b, true, carry); cpsr_=(cpsr_&~(kCpsrN|kCpsrZ|kCpsrC))|(res&kCpsrN)|(res==0?kCpsrZ:0u)|(carry?kCpsrC:0u); r_[rd]=res; break;
                case 0x5: { uint64_t t = static_cast<uint64_t>(a)+b+((cpsr_&kCpsrC)?1u:0u); res=static_cast<uint32_t>(t); cpsr_=(cpsr_&~(kCpsrN|kCpsrZ|kCpsrC|kCpsrV))|(res&kCpsrN)|(res==0?kCpsrZ:0u)|(t>>32?kCpsrC:0u)|((((~(a^b))&(a^res))>>31)?kCpsrV:0u); r_[rd]=res; break; }
                case 0x6: { uint32_t sub = b + ((cpsr_&kCpsrC)?0u:1u); res = a - sub; cpsr_=(cpsr_&~(kCpsrN|kCpsrZ|kCpsrC|kCpsrV))|(res&kCpsrN)|(res==0?kCpsrZ:0u)|(a>=b&&(a!=b||(cpsr_&kCpsrC))?kCpsrC:0u)|((((a^b)&(a^res))>>31)?kCpsrV:0u); r_[rd]=res; break; }
                case 0x7: res = barrelShift(a, 3, b, true, carry); cpsr_=(cpsr_&~(kCpsrN|kCpsrZ|kCpsrC))|(res&kCpsrN)|(res==0?kCpsrZ:0u)|(carry?kCpsrC:0u); r_[rd]=res; break;
                case 0x8: setNZ(a & b); break;
                case 0x9: res = 0u - b; setSubFlags(0u, b, res); r_[rd] = res; break;
                case 0xA: setSubFlags(a, b, a - b); break;
                case 0xB: setAddFlags(a, b, a + b); break;
                case 0xC: res = a | b; setNZ(res); r_[rd] = res; break;
                case 0xD: res = a * b; setNZ(res); r_[rd] = res; return 3;
                case 0xE: res = a & ~b; setNZ(res); r_[rd] = res; break;
                case 0xF: res = ~b; setNZ(res); r_[rd] = res; break;
            }
            return 1;
        }
        if ((instr & 0xFC00u) == 0x4400u) { // Format 5: Hi reg / BX
            uint16_t op = (instr >> 8) & 3u;
            uint32_t rd = (instr & 7u) | ((instr & 0x80u) >> 4);
            uint32_t rs = ((instr >> 3) & 7u) | ((instr & 0x40u) >> 3);
            uint32_t b = (rs == 15) ? (pc + 4u) : r_[rs];
            if (op == 3) { // BX
                if (b & 1u) { r_[15] = b & ~1u; }
                else { cpsr_ &= ~kCpsrT; r_[15] = b & ~3u; }
                return 3;
            }
            uint32_t a = (rd == 15) ? (pc + 4u) : r_[rd];
            if (op == 0) { uint32_t res = a + b; if (rd == 15) r_[15] = res & ~1u; else r_[rd] = res; }
            else if (op == 1) setSubFlags(a, b, a - b);
            else { if (rd == 15) r_[15] = b & ~1u; else r_[rd] = b; }
            return 1;
        }
        if ((instr & 0xF800u) == 0x4800u) { // Format 6: PC-relative LDR
            uint32_t addr = ((pc + 4u) & ~3u) + ((instr & 0xFFu) << 2);
            r_[(instr >> 8) & 7u] = r32(addr);
            return 3;
        }
        // Format 7 & 8: Reg-offset LDR/STR
        uint32_t addr = r_[(instr >> 3) & 7u] + r_[(instr >> 6) & 7u];
        uint32_t rd = instr & 7u;
        if ((instr & 0x0200u) == 0) {
            uint16_t op = (instr >> 10) & 3u;
            if (op == 0) w32(addr, r_[rd]);
            else if (op == 1) w8(addr, static_cast<uint8_t>(r_[rd]));
            else if (op == 2) r_[rd] = ror32(r32(addr), (addr & 3u) * 8u);
            else r_[rd] = r8(addr);
        } else {
            uint16_t op = (instr >> 10) & 3u;
            if (op == 0) w16(addr, static_cast<uint16_t>(r_[rd]));
            else if (op == 1) r_[rd] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(r8(addr))));
            else if (op == 2) r_[rd] = r16(addr);
            else r_[rd] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(r16(addr))));
        }
        return 3;
    }
    if (top == 3) { // Format 9: Imm-offset LDR/STR
        uint16_t op = (instr >> 11) & 3u;
        uint32_t imm = (instr >> 6) & 0x1Fu;
        uint32_t rb = (instr >> 3) & 7u, rd = instr & 7u;
        if (op == 0) w32(r_[rb] + (imm << 2), r_[rd]);
        else if (op == 1) { uint32_t a = r_[rb] + (imm << 2); r_[rd] = ror32(r32(a), (a & 3u) * 8u); }
        else if (op == 2) w8(r_[rb] + imm, static_cast<uint8_t>(r_[rd]));
        else r_[rd] = r8(r_[rb] + imm);
        return 3;
    }
    if (top == 4) {
        if ((instr & 0xF000u) == 0x8000u) { // Format 10: LDRH/STRH
            uint32_t addr = r_[(instr >> 3) & 7u] + (((instr >> 6) & 0x1Fu) << 1);
            uint32_t rd = instr & 7u;
            if (instr & 0x0800u) r_[rd] = r16(addr); else w16(addr, static_cast<uint16_t>(r_[rd]));
        } else { // Format 11: SP-relative LDR/STR
            uint32_t addr = r_[13] + ((instr & 0xFFu) << 2);
            uint32_t rd = (instr >> 8) & 7u;
            if (instr & 0x0800u) r_[rd] = ror32(r32(addr), (addr & 3u) * 8u); else w32(addr, r_[rd]);
        }
        return 3;
    }
    if (top == 5) {
        if ((instr & 0xF000u) == 0xA000u) { // Format 12: Load address
            uint32_t rd = (instr >> 8) & 7u;
            uint32_t imm = (instr & 0xFFu) << 2;
            r_[rd] = (instr & 0x0800u) ? (r_[13] + imm) : (((pc + 4u) & ~3u) + imm);
            return 1;
        }
        if ((instr & 0xFF00u) == 0xB000u) { // Format 13: Add offset to SP
            uint32_t imm = (instr & 0x7Fu) << 2;
            r_[13] = (instr & 0x80u) ? (r_[13] - imm) : (r_[13] + imm);
            return 1;
        }
        if ((instr & 0xF600u) == 0xB400u) { // Format 14: PUSH / POP
            bool L = (instr & 0x0800u) != 0, R = (instr & 0x0100u) != 0;
            uint8_t rlist = static_cast<uint8_t>(instr & 0xFFu);
            if (L) {
                for (int i = 0; i < 8; ++i) if (rlist & (1u << i)) { r_[i] = r32(r_[13]); r_[13] += 4u; }
                if (R) {
                    uint32_t v = r32(r_[13]); r_[13] += 4u;
                    if (v & 1u) r_[15] = v & ~1u; else { cpsr_ &= ~kCpsrT; r_[15] = v & ~3u; }
                }
            } else {
                if (R) { r_[13] -= 4u; w32(r_[13], r_[14]); }
                for (int i = 7; i >= 0; --i) if (rlist & (1u << i)) { r_[13] -= 4u; w32(r_[13], r_[i]); }
            }
            return 4;
        }
        return 1;
    }
    if (top == 6) {
        if ((instr & 0xF000u) == 0xC000u) { // Format 15: LDMIA/STMIA
            uint32_t rb = (instr >> 8) & 7u;
            uint8_t rlist = static_cast<uint8_t>(instr & 0xFFu);
            uint32_t addr = r_[rb];
            bool L = (instr & 0x0800u) != 0;
            for (int i = 0; i < 8; ++i) {
                if (rlist & (1u << i)) {
                    if (L) r_[i] = r32(addr); else w32(addr, r_[i]);
                    addr += 4u;
                }
            }
            if (!(L && (rlist & (1u << rb)))) r_[rb] = addr;
            return 3;
        }
        if ((instr & 0xFF00u) == 0xDF00u) { // Format 17: SWI
            execSwi(static_cast<uint8_t>(instr & 0xFFu));
            return 3;
        }
        // Format 16: Conditional branch
        uint32_t cond = (instr >> 8) & 0xFu;
        if (checkCond(cond)) {
            int32_t off = static_cast<int32_t>(static_cast<int8_t>(instr & 0xFFu)) << 1;
            r_[15] = pc + 4u + static_cast<uint32_t>(off);
            return 3;
        }
        return 1;
    }
    // top == 7: Format 18 & 19
    if ((instr & 0xF800u) == 0xE000u) { // Format 18: Unconditional branch
        int32_t off = static_cast<int32_t>(instr << 21) >> 20;
        r_[15] = pc + 4u + static_cast<uint32_t>(off);
        return 3;
    }
    if ((instr & 0xF800u) == 0xF000u) { // Format 19 part 1: BL prefix
        int32_t off = static_cast<int32_t>(instr << 21) >> 9;
        r_[14] = pc + 4u + static_cast<uint32_t>(off);
        return 1;
    }
    if ((instr & 0xF800u) == 0xF800u) { // Format 19 part 2: BL suffix
        uint32_t target = r_[14] + ((instr & 0x7FFu) << 1);
        r_[14] = (pc + 2u) | 1u;
        r_[15] = target;
        return 3;
    }
    return 1;
}

void GbaCore::renderBgMode012(int y, int bg, uint16_t bgcnt, uint32_t* line, uint8_t* prio, bool affine) {
    uint8_t bgPrio = bgcnt & 3u;
    uint32_t charBase = ((bgcnt >> 2) & 3u) * 0x4000u;
    uint32_t scrBase = ((bgcnt >> 8) & 0x1Fu) * 0x0800u;
    bool is8bpp = (bgcnt & 0x80u) != 0;
    uint16_t sz = (bgcnt >> 14) & 3u;

    if (!affine) {
        int mapW = (sz & 1u) ? 512 : 256;
        int mapH = (sz & 2u) ? 512 : 256;
        int hofs = rd16(&io_[0x10 + bg * 4]) & 0x1FFu;
        int vofs = rd16(&io_[0x12 + bg * 4]) & 0x1FFu;
        int py = (y + vofs) & (mapH - 1);
        int ty = (py >> 3) & 31;
        int fy = py & 7;
        uint32_t rowBlock = (py >= 256) ? ((mapW == 512) ? 0x1000u : 0x0800u) : 0u;

        for (int x = 0; x < kWidth; ++x) {
            if (prio[x] <= bgPrio) continue;
            int px = (x + hofs) & (mapW - 1);
            int tx = (px >> 3) & 31;
            int fx = px & 7;
            uint32_t mapOff = scrBase + rowBlock + ((px >= 256) ? 0x0800u : 0u) + static_cast<uint32_t>((ty * 32 + tx) * 2);
            uint16_t entry = rd16(&vram_[mapOff & 0x17FFEu]);
            uint32_t tile = entry & 0x3FFu;
            int ufx = (entry & 0x0400u) ? (7 - fx) : fx;
            int ufy = (entry & 0x0800u) ? (7 - fy) : fy;
            uint8_t cidx = 0;
            if (is8bpp) {
                uint32_t addr = charBase + tile * 64u + ufy * 8u + ufx;
                if (addr < 0x10000u) cidx = vram_[addr];
            } else {
                uint32_t addr = charBase + tile * 32u + ufy * 4u + (ufx >> 1);
                if (addr < 0x10000u) {
                    uint8_t b = vram_[addr];
                    cidx = (ufx & 1) ? (b >> 4) : (b & 0xFu);
                    if (cidx) cidx |= static_cast<uint8_t>(((entry >> 12) & 0xFu) << 4);
                }
            }
            if ((cidx & (is8bpp ? 0xFFu : 0x0Fu)) != 0) {
                line[x] = rgb555Lut_[rd16(&pal_[cidx * 2u]) & 0x7FFFu];
                prio[x] = bgPrio;
            }
        }
    } else {
        int dim = 128 << sz;
        int tilesPerRow = dim >> 3;
        bool wrap = (bgcnt & 0x2000u) != 0;
        uint32_t baseIo = (bg == 2) ? 0x20u : 0x30u;
        int16_t pa = static_cast<int16_t>(rd16(&io_[baseIo + 0]));
        int16_t pc = static_cast<int16_t>(rd16(&io_[baseIo + 4]));
        int32_t rx = (bg == 2) ? bg2RefX_ : bg3RefX_;
        int32_t ry = (bg == 2) ? bg2RefY_ : bg3RefY_;

        for (int x = 0; x < kWidth; ++x) {
            if (prio[x] <= bgPrio) { rx += pa; ry += pc; continue; }
            int px = rx >> 8;
            int py = ry >> 8;
            rx += pa; ry += pc;
            if (wrap) { px &= (dim - 1); py &= (dim - 1); }
            else if (px < 0 || py < 0 || px >= dim || py >= dim) continue;
            uint8_t tile = vram_[(scrBase + (py >> 3) * tilesPerRow + (px >> 3)) & 0x17FFFu];
            uint8_t cidx = vram_[(charBase + tile * 64u + (py & 7) * 8u + (px & 7)) & 0x17FFFu];
            if (cidx != 0) {
                line[x] = rgb555Lut_[rd16(&pal_[cidx * 2u]) & 0x7FFFu];
                prio[x] = bgPrio;
            }
        }
        int16_t pb = static_cast<int16_t>(rd16(&io_[baseIo + 2]));
        int16_t pd = static_cast<int16_t>(rd16(&io_[baseIo + 6]));
        if (bg == 2) { bg2RefX_ += pb; bg2RefY_ += pd; }
        else { bg3RefX_ += pb; bg3RefY_ += pd; }
    }
}

void GbaCore::renderSprites(int y, uint32_t* line, uint8_t* prio, uint8_t* objMask) {
    uint16_t dispcnt = rd16(&io_[0x00]);
    bool map1D = (dispcnt & 0x0040u) != 0;
    uint32_t bgMode = dispcnt & 7u;
    uint32_t tileBase = (bgMode >= 3) ? 0x14000u : 0x10000u;

    static constexpr int kW[4][4] = {{8,16,32,64},{16,32,32,64},{8,8,16,32},{8,8,8,8}};
    static constexpr int kH[4][4] = {{8,16,32,64},{8,8,16,32},{16,32,32,64},{8,8,8,8}};

    for (int i = 127; i >= 0; --i) {
        uint16_t a0 = rd16(&oam_[i * 8 + 0]);
        uint16_t a1 = rd16(&oam_[i * 8 + 2]);
        uint16_t a2 = rd16(&oam_[i * 8 + 4]);
        bool aff = (a0 & 0x0100u) != 0;
        bool dbl = (a0 & 0x0200u) != 0;
        if (!aff && dbl) continue; // Disabled sprite
        uint16_t objMode = (a0 >> 10) & 3u;
        if (objMode == 2) continue; // OBJ window only

        int shape = (a0 >> 14) & 3u;
        int size = (a1 >> 14) & 3u;
        int w = kW[shape][size];
        int h = kH[shape][size];
        int boxW = (aff && dbl) ? (w * 2) : w;
        int boxH = (aff && dbl) ? (h * 2) : h;

        int sy = a0 & 0xFFu;
        if (sy >= 160) sy -= 256;
        if (y < sy || y >= sy + boxH) continue;

        int sx = a1 & 0x1FFu;
        if (sx >= 240) sx -= 512;

        uint8_t sPrio = static_cast<uint8_t>((a2 >> 10) & 3u);
        bool is8bpp = (a0 & 0x2000u) != 0;
        uint32_t tileNum = a2 & 0x3FFu;
        uint32_t palBank = (a2 >> 12) & 0xFu;

        int16_t pa = 0x100, pb = 0, pc = 0, pd = 0x100;
        if (aff) {
            int pIdx = (a1 >> 9) & 0x1Fu;
            pa = static_cast<int16_t>(rd16(&oam_[pIdx * 32 + 6]));
            pb = static_cast<int16_t>(rd16(&oam_[pIdx * 32 + 14]));
            pc = static_cast<int16_t>(rd16(&oam_[pIdx * 32 + 22]));
            pd = static_cast<int16_t>(rd16(&oam_[pIdx * 32 + 30]));
        }

        int halfBoxW = boxW >> 1, halfBoxH = boxH >> 1;
        int halfW = w >> 1, halfH = h >> 1;
        int ly = y - sy;
        bool hflip = !aff && ((a1 & 0x1000u) != 0);
        bool vflip = !aff && ((a1 & 0x2000u) != 0);

        for (int lx = 0; lx < boxW; ++lx) {
            int x = sx + lx;
            if (x < 0 || x >= kWidth) continue;
            if (sPrio > prio[x]) continue;

            int tx, ty;
            if (aff) {
                int dx = lx - halfBoxW;
                int dy = ly - halfBoxH;
                tx = ((pa * dx + pb * dy) >> 8) + halfW;
                ty = ((pc * dx + pd * dy) >> 8) + halfH;
                if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
            } else {
                tx = hflip ? (w - 1 - lx) : lx;
                ty = vflip ? (h - 1 - ly) : ly;
            }

            int tileX = tx >> 3, tileY = ty >> 3;
            uint32_t tOff;
            if (map1D) {
                uint32_t step = is8bpp ? 2u : 1u;
                tOff = tileNum + static_cast<uint32_t>((tileY * (w >> 3) + tileX) * step);
            } else {
                tOff = (tileNum & ~((is8bpp ? 1u : 0u))) + static_cast<uint32_t>(tileY * 32 + tileX * (is8bpp ? 2 : 1));
            }
            uint32_t addr = 0x10000u + ((tOff & 0x3FFu) * 32u);
            if (addr < tileBase) continue;

            uint8_t cidx = 0;
            if (is8bpp) {
                uint32_t pAddr = addr + static_cast<uint32_t>((ty & 7) * 8 + (tx & 7));
                if (pAddr < 0x18000u) cidx = vram_[pAddr];
            } else {
                uint32_t pAddr = addr + static_cast<uint32_t>((ty & 7) * 4 + ((tx & 7) >> 1));
                if (pAddr < 0x18000u) {
                    uint8_t b = vram_[pAddr];
                    cidx = (tx & 1) ? (b >> 4) : (b & 0xFu);
                    if (cidx) cidx |= static_cast<uint8_t>(palBank << 4);
                }
            }
            if ((cidx & (is8bpp ? 0xFFu : 0x0Fu)) != 0) {
                line[x] = rgb555Lut_[rd16(&pal_[0x200u + cidx * 2u]) & 0x7FFFu];
                prio[x] = sPrio;
                objMask[x] = 1;
            }
        }
    }
}

void GbaCore::renderScanline(int y) {
    uint16_t dispcnt = rd16(&io_[0x00]);
    uint32_t* line = &fb_[y * kWidth];
    uint32_t backdrop = rgb555Lut_[rd16(&pal_[0]) & 0x7FFFu];

    if (dispcnt & 0x0080u) { // Forced blank
        std::fill(line, line + kWidth, 0xFFFFFFFFu);
        return;
    }

    uint32_t mode = dispcnt & 7u;
    std::array<uint8_t, kWidth> prio;
    std::array<uint8_t, kWidth> objMask{};
    prio.fill(4);
    std::fill(line, line + kWidth, backdrop);

    if (mode == 0 || mode == 1 || mode == 2) {
        for (int bg = 0; bg < 4; ++bg) {
            if (!(dispcnt & (0x0100u << bg))) continue;
            if (mode == 1 && bg == 3) continue;
            if (mode == 2 && bg < 2) continue;
            bool aff = (mode == 1 && bg == 2) || (mode == 2 && bg >= 2);
            renderBgMode012(y, bg, rd16(&io_[0x08 + bg * 2]), line, prio.data(), aff);
        }
    } else if (mode == 3) {
        if (dispcnt & 0x0400u) {
            for (int x = 0; x < kWidth; ++x) {
                line[x] = rgb555Lut_[rd16(&vram_[(y * kWidth + x) * 2]) & 0x7FFFu];
                prio[x] = 2;
            }
        }
    } else if (mode == 4) {
        if (dispcnt & 0x0400u) {
            uint32_t base = (dispcnt & 0x0010u) ? 0xA000u : 0u;
            for (int x = 0; x < kWidth; ++x) {
                uint8_t idx = vram_[base + y * kWidth + x];
                if (idx) {
                    line[x] = rgb555Lut_[rd16(&pal_[idx * 2u]) & 0x7FFFu];
                    prio[x] = 2;
                }
            }
        }
    } else if (mode == 5) {
        if ((dispcnt & 0x0400u) && y < 128) {
            uint32_t base = (dispcnt & 0x0010u) ? 0xA000u : 0u;
            for (int x = 0; x < 160; ++x) {
                line[x] = rgb555Lut_[rd16(&vram_[base + (y * 160 + x) * 2]) & 0x7FFFu];
                prio[x] = 2;
            }
        }
    }

    if (dispcnt & 0x1000u) {
        renderSprites(y, line, prio.data(), objMask.data());
    }
}

void GbaCore::runFrame(bool skipRender, AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQ) {
    (void)lowAudioQ;
    const int sr = audio ? audio->sampleRate() : 44100;
    const float cyclesPerSample = (16777216.0f * static_cast<float>(std::max(1, ffMul))) / static_cast<float>(sr);
    bool emitFrameAudio = (audio && !mute);
    bool renderThis = !skipRender;

        // Reload BG2/BG3 affine reference points at start of frame
        bg2RefX_ = static_cast<int32_t>(rd32(&io_[0x28]) << 4) >> 4;
        bg2RefY_ = static_cast<int32_t>(rd32(&io_[0x2C]) << 4) >> 4;
        bg3RefX_ = static_cast<int32_t>(rd32(&io_[0x38]) << 4) >> 4;
        bg3RefY_ = static_cast<int32_t>(rd32(&io_[0x3C]) << 4) >> 4;

        for (int y = 0; y < 228; ++y) {
            vcount_ = static_cast<uint16_t>(y);
            uint16_t dispstat = rd16(&io_[0x04]);
            uint8_t lyc = static_cast<uint8_t>(dispstat >> 8);
            if (y == lyc) {
                dispstat |= 4u;
                if (dispstat & 0x20u) raiseIrq(kIrqVCount);
            } else {
                dispstat &= ~4u;
            }
            if (y == 160) {
                dispstat |= 1u;
                if (dispstat & 0x08u) raiseIrq(kIrqVBlank);
                triggerDma(1); // VBlank DMA
            } else if (y == 0) {
                dispstat &= ~1u;
            }
            wr16(&io_[0x04], dispstat & ~2u);

            // HDraw (960 cycles)
            int cyc = 0;
            while (cyc < kHDrawCycles) {
                checkIrq();
                if (halted_) {
                    int rem = kHDrawCycles - cyc;
                    tickTimers(rem);
                    cyc = kHDrawCycles;
                    break;
                }
                int step = (cpsr_ & kCpsrT) ? stepThumb() : stepArm();
                cyc += step;
                tickTimers(step);
            }

            // Enter HBlank
            if (y < 160) {
                if (renderThis) renderScanline(y);
                triggerDma(2); // HBlank DMA
            }
            dispstat = rd16(&io_[0x04]) | 2u;
            wr16(&io_[0x04], dispstat);
            if (dispstat & 0x10u) raiseIrq(kIrqHBlank);

            // HBlank (272 cycles)
            cyc = 0;
            const int hblankCyc = kCyclesPerScanline - kHDrawCycles;
            while (cyc < hblankCyc) {
                checkIrq();
                if (halted_) {
                    int rem = hblankCyc - cyc;
                    tickTimers(rem);
                    break;
                }
                int step = (cpsr_ & kCpsrT) ? stepThumb() : stepArm();
                cyc += step;
                tickTimers(step);
            }

            if (emitFrameAudio) {
                bool masterOn = (rd16(&io_[0x84]) & 0x0080u) != 0;
                audioAccum_ += static_cast<float>(kCyclesPerScanline);
                while (audioAccum_ >= cyclesPerSample) {
                    audioAccum_ -= cyclesPerSample;
                    if (!masterOn) {
                        audio->pushSample(0.0f, 0.0f);
                        continue;
                    }
                    uint16_t sndCntH = rd16(&io_[0x82]);
                    float a = (sndCntH & 0x0004u) ? (dsSampleA_ / 128.0f) : (dsSampleA_ / 256.0f);
                    float b = (sndCntH & 0x0008u) ? (dsSampleB_ / 128.0f) : (dsSampleB_ / 256.0f);
                    float l = 0.0f, r = 0.0f;
                    if (sndCntH & 0x0200u) l += a;
                    if (sndCntH & 0x0100u) r += a;
                    if (sndCntH & 0x2000u) l += b;
                    if (sndCntH & 0x1000u) r += b;
                    l = std::max(-1.0f, std::min(1.0f, l * vol * 0.7f));
                    r = std::max(-1.0f, std::min(1.0f, r * vol * 0.7f));
                    audio->pushSample(l, r);
                }
            }
        }
}

std::vector<uint8_t> GbaCore::saveState() const {
    std::vector<uint8_t> out;
    out.reserve(400 * 1024);
    auto append = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    const char magic[8] = {'A','M','Y','S','T','G','B','A'};
    append(magic, 8);
    append(r_, sizeof(r_));
    append(&cpsr_, sizeof(cpsr_));
    append(&spsr_, sizeof(spsr_));
    append(bankR13_, sizeof(bankR13_));
    append(bankR14_, sizeof(bankR14_));
    append(bankSpsr_, sizeof(bankSpsr_));
    append(fiqR8_12_, sizeof(fiqR8_12_));
    append(usrR8_12_, sizeof(usrR8_12_));
    append(&halted_, sizeof(halted_));
    append(&ime_, sizeof(ime_));
    append(&ie_, sizeof(ie_));
    append(&if_, sizeof(if_));
    append(&vcount_, sizeof(vcount_));
    append(ewram_.data(), ewram_.size());
    append(iwram_.data(), iwram_.size());
    append(pal_.data(), pal_.size());
    append(vram_.data(), vram_.size());
    append(oam_.data(), oam_.size());
    append(io_.data(), io_.size());
    uint32_t savSz = static_cast<uint32_t>(saveMem_.size());
    append(&savSz, sizeof(savSz));
    if (savSz > 0) append(saveMem_.data(), savSz);
    return out;
}

bool GbaCore::loadState(const uint8_t* data, size_t size) {
    if (!data || size < 16 || std::memcmp(data, "AMYSTGBA", 8) != 0) return false;
    size_t pos = 8;
    auto take = [&](void* p, size_t n) -> bool {
        if (pos + n > size) return false;
        std::memcpy(p, data + pos, n);
        pos += n;
        return true;
    };
    if (!take(r_, sizeof(r_))) return false;
    if (!take(&cpsr_, sizeof(cpsr_))) return false;
    if (!take(&spsr_, sizeof(spsr_))) return false;
    if (!take(bankR13_, sizeof(bankR13_))) return false;
    if (!take(bankR14_, sizeof(bankR14_))) return false;
    if (!take(bankSpsr_, sizeof(bankSpsr_))) return false;
    if (!take(fiqR8_12_, sizeof(fiqR8_12_))) return false;
    if (!take(usrR8_12_, sizeof(usrR8_12_))) return false;
    if (!take(&halted_, sizeof(halted_))) return false;
    if (!take(&ime_, sizeof(ime_))) return false;
    if (!take(&ie_, sizeof(ie_))) return false;
    if (!take(&if_, sizeof(if_))) return false;
    if (!take(&vcount_, sizeof(vcount_))) return false;
    if (!take(ewram_.data(), ewram_.size())) return false;
    if (!take(iwram_.data(), iwram_.size())) return false;
    if (!take(pal_.data(), pal_.size())) return false;
    if (!take(vram_.data(), vram_.size())) return false;
    if (!take(oam_.data(), oam_.size())) return false;
    if (!take(io_.data(), io_.size())) return false;
    uint32_t savSz = 0;
    if (!take(&savSz, sizeof(savSz))) return false;
    if (savSz > 0 && pos + savSz <= size) {
        saveMem_.resize(savSz);
        std::memcpy(saveMem_.data(), data + pos, savSz);
    }
    return true;
}
