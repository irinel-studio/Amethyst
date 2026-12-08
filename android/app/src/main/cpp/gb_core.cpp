#include "gb_core.hpp"
#include <algorithm>
#include <cstring>
#include <ctime>

namespace {
// Código 1 do cabeçalho = 2 KB (cartuchos antigos); antes era tratado como "sem RAM" e o save se perdia.
constexpr size_t kRamSizes[6] = {0, 0x800, 0x2000, 0x8000, 0x20000, 0x10000};
constexpr uint16_t kTimerPeriods[4] = {1024, 16, 64, 256};
constexpr uint8_t kTimerShift[4] = {10, 4, 6, 8};
// Bits que sempre leem 1 nos registradores de som (FF10-FF2F), como no aparelho de verdade.
constexpr uint8_t kApuReadMask[32] = {
    0x80, 0x3F, 0x00, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F, 0xFF, 0x9F, 0xFF, 0xBF, 0xFF,
    0xFF, 0x00, 0x00, 0xBF, 0x00, 0x00, 0x70, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};
constexpr uint8_t kNrx2[4] = {0x12, 0x17, 0x00, 0x21};
constexpr uint8_t kNrx4[4] = {0x14, 0x19, 0x1E, 0x23};
constexpr uint8_t kDuty[4][8] = {
    {0, 0, 0, 0, 0, 0, 0, 1},
    {1, 0, 0, 0, 0, 0, 0, 1},
    {1, 0, 0, 0, 0, 1, 1, 1},
    {0, 1, 1, 1, 1, 1, 1, 0}
};
// Média exata da onda quadrada (tabela de 8 passos, 1 período = 1.0) no trecho [a, a + inc), com a < 1 e inc < 1.
// Pegar só o valor num instante (como antes) faz as bordas da onda "pularem" de amostra em amostra:
// isso gera notas fantasmas fora do tom (aliasing) só ~15-25 dB abaixo da música, ouvidas como chiado/aspereza.
inline float dutyAvg(const uint8_t* t, float a, float inc) {
    auto integ = [t](float p) -> float {               // integral de 0 até p, p em [0, 2)
        float base = 0.0f;
        if (p >= 1.0f) {
            for (int i = 0; i < 8; ++i) base += t[i];
            base *= 0.125f;
            p -= 1.0f;
        }
        const float x = p * 8.0f;
        int k = static_cast<int>(x);
        if (k > 7) k = 7;
        float acc = 0.0f;
        for (int i = 0; i < k; ++i) acc += t[i];
        return base + (acc + t[k] * (x - static_cast<float>(k))) * 0.125f;
    };
    return (integ(a + inc) - integ(a)) / inc;
}
constexpr uint32_t kPalettes[4][4] = {
    {0xFF0FBC9B, 0xFF0FAC8B, 0xFF306230, 0xFF0F380F},
    {0xFF9FDCCA, 0xFF0FBC9B, 0xFF306230, 0xFF0F380F},
    {0xFFB8E8F8, 0xFF40A0D8, 0xFF205080, 0xFF101828},
    {0xFFFFFFFF, 0xFFAAAAAA, 0xFF555555, 0xFF000000}
};

struct ExpandLut {
    uint16_t t[256]{};
    constexpr ExpandLut() {
        for (int v = 0; v < 256; ++v) {
            uint16_t out = 0;
            for (int b = 0; b < 8; ++b) {
                if ((v >> b) & 1) out |= static_cast<uint16_t>(1u << (b * 2));
            }
            t[v] = out;
        }
    }
};
constexpr ExpandLut kExpand;

// Igual ao kExpand, mas com os pontos já na ordem da tela (ponto 0 = bit 7 do tile): o laço de desenho
// só precisa de "& 3" e ">> 2" por ponto, sem calcular deslocamento.
struct ExpandRevLut {
    uint16_t t[256]{};
    constexpr ExpandRevLut() {
        for (int v = 0; v < 256; ++v) {
            uint16_t out = 0;
            for (int b = 0; b < 8; ++b) {
                if ((v >> b) & 1) out |= static_cast<uint16_t>(1u << ((7 - b) * 2));
            }
            t[v] = out;
        }
    }
};
constexpr ExpandRevLut kExpandRev;

// Linha de um tile (2 bytes) com os 8 pontos em ordem de tela, 2 bits cada.
inline uint32_t tileRow(uint8_t lo, uint8_t hi, bool flipX) {
    return flipX ? static_cast<uint32_t>(kExpand.t[lo] | (kExpand.t[hi] << 1))
                 : static_cast<uint32_t>(kExpandRev.t[lo] | (kExpandRev.t[hi] << 1));
}

inline uint32_t cc15(uint16_t c) {
    uint32_t r = c & 31;
    uint32_t g = (c >> 5) & 31;
    uint32_t b = (c >> 10) & 31;
    uint32_t rr = std::min<uint32_t>(255u, ((r * 26u + g * 4u + b * 2u) * 264u) >> 10);
    uint32_t gg = std::min<uint32_t>(255u, ((g * 24u + b * 6u + r * 2u) * 264u) >> 10);
    uint32_t bb = std::min<uint32_t>(255u, ((b * 25u + g * 4u + r * 3u) * 264u) >> 10);
    return 0xFF000000u | (bb << 16) | (gg << 8) | rr;
}
// "Correção de cor LCD" feita aqui, uma vez por cor da paleta, em vez de em cada pixel da tela na GPU.
// Mesma conta do shader de efeitos (gamma ~1.16 + mistura de canais), para o resultado ser igual.
inline uint32_t lcdAdjust(uint32_t abgr) {
    const float r = static_cast<float>(abgr & 0xFF) / 255.0f;
    const float g = static_cast<float>((abgr >> 8) & 0xFF) / 255.0f;
    const float b = static_cast<float>((abgr >> 16) & 0xFF) / 255.0f;
    const float lr = r * (0.84f + 0.16f * r), lg = g * (0.84f + 0.16f * g), lb = b * (0.84f + 0.16f * b);
    auto to8 = [](float v) -> uint32_t {
        v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        return static_cast<uint32_t>(v * 255.0f + 0.5f);
    };
    const uint32_t rr = to8(0.86f * lr + 0.10f * lg + 0.04f * lb);
    const uint32_t gg = to8(0.05f * lr + 0.85f * lg + 0.10f * lb);
    const uint32_t bb = to8(0.02f * lr + 0.12f * lg + 0.86f * lb);
    return (abgr & 0xFF000000u) | (bb << 16) | (gg << 8) | rr;
}
} // namespace

uint32_t GbCore::cgbColor(const uint8_t* pal, int idx) const {
    const uint32_t c = cc15(static_cast<uint16_t>(pal[idx * 2] | (pal[idx * 2 + 1] << 8)));
    return lcdOn_ ? lcdAdjust(c) : c;
}

void GbCore::applyColorMode() {
    for (int i = 0; i < 4; ++i) dmgPal_[i] = lcdOn_ ? lcdAdjust(dmgBase_[i]) : dmgBase_[i];
    syncPal();
    frameDirty_ = true;
}

void GbCore::pollColorMode() {
    const bool want = lcdReq_.load(std::memory_order_relaxed);
    if (want != lcdOn_) {
        lcdOn_ = want;
        applyColorMode();
    }
}

GbCore::GbCore() {
    for (int i = 0; i < 2048; ++i) {
        invPeriod_[i] = 1.0f / static_cast<float>(2048 - i);
    }
    rom_.assign(0x8000, 0);
    setDmgPalette(0);
    reset();
}

void GbCore::setDmgPalette(int idx) {
    if (idx < 0 || idx > 3) idx = 0;
    std::memcpy(dmgBase_, kPalettes[idx], sizeof(dmgBase_));
    applyColorMode();
}

void GbCore::setCustomDmgPalette(uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3) {
    auto argbToAbgr = [](uint32_t c) -> uint32_t {
        uint32_t r = (c >> 16) & 0xFF;
        uint32_t g = (c >> 8) & 0xFF;
        uint32_t b = c & 0xFF;
        return 0xFF000000u | (b << 16) | (g << 8) | r;
    };
    dmgBase_[0] = argbToAbgr(c0);
    dmgBase_[1] = argbToAbgr(c1);
    dmgBase_[2] = argbToAbgr(c2);
    dmgBase_[3] = argbToAbgr(c3);
    applyColorMode();
}

bool GbCore::hasRtc() const {
    if (rom_.size() <= 0x147) return false;
    uint8_t ty = rom_[0x147];
    return ty == 15 || ty == 16;
}

void GbCore::tickRtc() {
    if (!hasRtc()) return;
    int64_t now = static_cast<int64_t>(std::time(nullptr));
    if (rtcLastSec_ == 0) {
        rtcLastSec_ = now;
        return;
    }
    if (rtc_[4] & 0x40) {
        rtcLastSec_ = now;
        return;
    }
    int64_t diff = now - rtcLastSec_;
    if (diff <= 0) return;
    rtcLastSec_ = now;
    int64_t s = rtc_[0] + diff;
    rtc_[0] = static_cast<uint8_t>(s % 60);
    int64_t m = rtc_[1] + (s / 60);
    rtc_[1] = static_cast<uint8_t>(m % 60);
    int64_t h = rtc_[2] + (m / 60);
    rtc_[2] = static_cast<uint8_t>(h % 24);
    int64_t d = (rtc_[3] | ((rtc_[4] & 1) << 8)) + (h / 24);
    if (d > 511) {
        rtc_[4] |= 0x80; // day carry
        d &= 511;
    }
    rtc_[3] = static_cast<uint8_t>(d & 0xFF);
    rtc_[4] = static_cast<uint8_t>((rtc_[4] & 0xFE) | ((d >> 8) & 1));
}

std::vector<uint8_t> GbCore::getRtcData() const {
    std::vector<uint8_t> out(13, 0);
    std::memcpy(out.data(), rtc_, 5);
    std::memcpy(out.data() + 5, &rtcLastSec_, 8);
    return out;
}

void GbCore::setRtcData(const uint8_t* data, size_t size) {
    if (!data || size < 13) return;
    std::memcpy(rtc_, data, 5);
    std::memcpy(&rtcLastSec_, data + 5, 8);
    tickRtc();
    std::memcpy(rtcLatched_, rtc_, 5);
}

void GbCore::setCheats(const std::vector<std::string>& codes) {
    cheats_.clear();
    hasRomCheats_ = false;
    auto hexVal = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        return -1;
    };
    for (const auto& raw : codes) {
        std::string clean;
        for (char ch : raw) {
            if (hexVal(ch) >= 0) clean.push_back(ch);
        }
        if (clean.size() == 8) {
            // GameShark: 01VVAAAA (little-endian addr)
            uint32_t v = 0;
            for (char ch : clean) v = (v << 4) | static_cast<uint32_t>(hexVal(ch));
            CheatCode c;
            c.isShark = true;
            c.val = static_cast<uint8_t>((v >> 16) & 0xFF);
            uint8_t lo = static_cast<uint8_t>((v >> 8) & 0xFF);
            uint8_t hi = static_cast<uint8_t>(v & 0xFF);
            c.addr = static_cast<uint16_t>((hi << 8) | lo);
            cheats_.push_back(c);
        } else if (clean.size() == 6 || clean.size() == 9) {
            // GameGenie: DD AAA [CC]
            auto h = [&](int idx) -> uint8_t {
                return static_cast<uint8_t>((hexVal(clean[idx]) << 4) | hexVal(clean[idx + 1]));
            };
            CheatCode c;
            c.isShark = false;
            c.val = h(0);
            uint16_t rawAddr = static_cast<uint16_t>(
                (hexVal(clean[2]) << 8) | (hexVal(clean[3]) << 4) | hexVal(clean[4]) |
                (((hexVal(clean[5]) ^ 0xF) & 0xF) << 12)
            );
            c.addr = rawAddr;
            if (clean.size() == 9) {
                uint8_t enc = h(6);
                uint8_t rot = static_cast<uint8_t>(((enc >> 2) | (enc << 6)) & 0xFF);
                c.cmp = rot ^ 0xBA;
                c.hasCmp = true;
            }
            cheats_.push_back(c);
            hasRomCheats_ = true;
        }
    }
}

void GbCore::applySharkCheats() {
    for (const auto& c : cheats_) {
        if (c.isShark && c.addr >= 0xA000 && c.addr < 0xFF80) {
            wb(c.addr, c.val);
        } else if (c.isShark && c.addr >= 0xFF80 && c.addr < 0xFFFF) {
            hram_[c.addr - 0xFF80] = c.val;
        }
    }
}

void GbCore::loadRom(const uint8_t* data, size_t size, int forceModel) {
    if (!data || size < 0x150) return;
    size_t pow2 = 0x8000;
    while (pow2 < size) pow2 <<= 1;
    rom_.assign(pow2, 0xFF);
    std::memcpy(rom_.data(), data, size);
    romMask_ = pow2 - 1;
    uint8_t ty = rom_[0x147];
    mbc_ = (ty >= 1 && ty <= 3) ? 1 : (ty == 5 || ty == 6) ? 2 : (ty >= 15 && ty <= 19) ? 3 : (ty >= 25 && ty <= 30) ? 5 : (ty == 0xFF) ? 6 : 0;
    rumble_ = (ty >= 0x1C && ty <= 0x1E);
    cgb_ = (forceModel == 1) ? false : (forceModel == 2) ? true : ((rom_[0x143] & 0x80) != 0);
    reset();
}

size_t GbCore::ramBankOff(int b) const {
    size_t sz = getSramSize();
    size_t banks = sz >= 0x2000 ? sz / 0x2000 : 1;
    return static_cast<size_t>(b & static_cast<int>(banks - 1)) << 13;
}

void GbCore::updateEramPages() {
    // MBC2 (RAM interna de 512 x 4 bits) e o modo infravermelho do HuC1 são lidos pelo caminho lento em rb().
    if (ren_ && mbc_ != 2 && !(mbc_ == 6 && huc1Ir_) && (mbc_ != 3 || rab_ < 4)) {
        const uint8_t* base = eram_ + rabOff_;
        readPage_[0xA] = base;
        readPage_[0xB] = base + 0x1000;
    } else {
        readPage_[0xA] = nullptr;
        readPage_[0xB] = nullptr;
    }
}

void GbCore::updatePages() {
    const uint8_t* romBase = rom_.data();
    const uint8_t* zeroBase = romBase + bank0Off_;
    readPage_[0x0] = zeroBase;
    readPage_[0x1] = zeroBase + 0x1000;
    readPage_[0x2] = zeroBase + 0x2000;
    readPage_[0x3] = zeroBase + 0x3000;
    const uint8_t* bankBase = romBase + bankOff_;
    readPage_[0x4] = bankBase;
    readPage_[0x5] = bankBase + 0x1000;
    readPage_[0x6] = bankBase + 0x2000;
    readPage_[0x7] = bankBase + 0x3000;
    const uint8_t* vramBase = vram_ + vbkOff_;
    readPage_[0x8] = vramBase;
    readPage_[0x9] = vramBase + 0x1000;
    updateEramPages();
    readPage_[0xC] = wram_;
    readPage_[0xD] = wram_ + sbOff_;
    readPage_[0xE] = wram_;
    readPage_[0xF] = nullptr;
    for (int i = 0; i < 16; ++i) writePage_[i] = nullptr;
    writePage_[0xC] = wram_;
    writePage_[0xD] = wram_ + sbOff_;
    writePage_[0xE] = wram_;
}

void GbCore::setBank(int b) {
    bank_ = b;
    size_t o = static_cast<size_t>(b) * 0x4000;
    bankOff_ = romMask_ ? (o & romMask_) : (o % rom_.size());
    const uint8_t* bankBase = rom_.data() + bankOff_;
    readPage_[0x4] = bankBase;
    readPage_[0x5] = bankBase + 0x1000;
    readPage_[0x6] = bankBase + 0x2000;
    readPage_[0x7] = bankBase + 0x3000;
}

void GbCore::syncPal() {
    for (int i = 0; i < 32; ++i) {
        bgc_[i] = cgbColor(bcp_, i);
        obc_[i] = cgbColor(ocp_, i);
    }
}

void GbCore::reset() {
    std::memset(vram_, 0, sizeof(vram_));
    std::memset(wram_, 0, sizeof(wram_));
    std::memset(oam_, 0, sizeof(oam_));
    std::memset(hram_, 0, sizeof(hram_));
    std::memset(eram_, 0, sizeof(eram_));
    std::memset(io_, 0, sizeof(io_));
    std::fill(std::begin(fb_), std::end(fb_), dmgPal_[0]);

    const uint8_t dmgR[8] = {0, 0x13, 0, 0xD8, 1, 0x4D, 0, 1};
    const uint8_t cgbR[8] = {0, 0, 0xFF, 0x56, 0, 0x0D, 0, 0x11};
    std::memcpy(r_, cgb_ ? cgbR : dmgR, 8);
    setF(0xB0);

    vbk_ = 0; vbkOff_ = 0;
    sb_ = 1; sbOff_ = 0x1000;
    hdmaStall_ = 0;
    dbl_ = 0; spd_ = 0; hon_ = false; hrem_ = 0; hs_ = 0; hd_ = 0;
    bcps_ = 0; ocps_ = 0;
    std::memset(bcp_, 255, sizeof(bcp_));
    std::memset(ocp_, 255, sizeof(ocp_));
    syncPal();

    sp_ = 0xFFFE; pc_ = 0x0100; ime_ = 0; eiP_ = 0; halted_ = false;
    ie_ = 0; if_ = 0xE1; div_ = 0xABCC; tacc_ = 0; dot_ = 0; ly_ = 0; wly_ = 0;
    setBank(1);
    rab_ = 0; rabOff_ = 0; b1_ = 1; b2_ = 0; mode_ = 0; eramDirty_ = false;
    bank0Off_ = 0; huc1Ir_ = false;
    // Cartucho sem MBC mas com RAM (tipos 08/09): a RAM fica sempre ligada.
    ren_ = (mbc_ == 0 && getSramSize() > 0);

    io_[0x24] = 0x77; io_[0x25] = 0xF3; io_[0x26] = 0xF1;
    apu_ = ApuState{};
    io_[0x40] = 0x91; io_[0x47] = 0xFC; io_[0x48] = 0xFF; io_[0x49] = 0xFF;
    dirs_.store(15, std::memory_order_relaxed);
    btns_.store(15, std::memory_order_relaxed);
    latchD_.store(0, std::memory_order_relaxed);
    latchB_.store(0, std::memory_order_relaxed);
    std::memset(rtc_, 0, sizeof(rtc_));
    std::memset(rtcLatched_, 0, sizeof(rtcLatched_));
    rtcLatchPrev_ = 0;
    rtcLastSec_ = static_cast<int64_t>(std::time(nullptr));
    serialActive_ = false;
    serialCycles_ = 0;
    ak_ = 0; hp0_ = 0.0f; hp1_ = 0.0f; lp0_ = 0.0f; lp1_ = 0.0f;
    frameDirty_ = true;
    updatePages();
}

void GbCore::setInput(uint8_t dirsMask, uint8_t btnsMask) {
    uint8_t nd = dirsMask & 15;
    uint8_t nb = btnsMask & 15;
    uint8_t prevD = dirs_.exchange(nd, std::memory_order_relaxed);
    uint8_t prevB = btns_.exchange(nb, std::memory_order_relaxed);
    latchD_.fetch_or(static_cast<uint8_t>(~nd & prevD & 15), std::memory_order_relaxed);
    latchB_.fetch_or(static_cast<uint8_t>(~nb & prevB & 15), std::memory_order_relaxed);
    if (((~nd & prevD) != 0) || ((~nb & prevB) != 0)) {
        if_ |= 16;
    }
}

size_t GbCore::getSramSize() const {
    if (rom_.size() <= 0x149) return 0;
    if (mbc_ == 2) return 512; // MBC2 tem 512 x 4 bits de RAM dentro do próprio chip
    uint8_t code = rom_[0x149];
    return code < 6 ? kRamSizes[code] : 0;
}

void GbCore::setSramData(const uint8_t* data, size_t size) {
    if (!data || !size) return;
    size_t n = std::min(size, sizeof(eram_));
    std::memcpy(eram_, data, n);
    eramDirty_ = false;
}

uint8_t GbCore::rb(uint16_t a) const {
    if (const uint8_t* p = readPage_[a >> 12]) {
        uint8_t v = p[a & 0x0FFF];
        if (__builtin_expect(hasRomCheats_ && a < 0x8000, 0)) {
            for (const auto& c : cheats_) {
                if (!c.isShark && c.addr == a && (!c.hasCmp || c.cmp == v)) return c.val;
            }
        }
        return v;
    }
    if (a < 0xC000) {
        if (ren_ && mbc_ == 3 && rab_ >= 8 && rab_ <= 12) return rtcLatched_[rab_ - 8];
        if (ren_ && mbc_ == 2) return static_cast<uint8_t>(eram_[a & 0x1FF] | 0xF0);
        if (mbc_ == 6 && huc1Ir_) return 0xC0; // HuC1 em modo infravermelho: "sem luz"
        return 255;
    }
    if (a < 0xFE00) return wram_[sbOff_ | (a & 0xFFF)];
    if (a < 0xFEA0) return oam_[a - 0xFE00];
    if (a < 0xFF00) return 255;
    if (a < 0xFF80) {
        switch (a) {
            case 0xFF00: {
                uint8_t s = io_[0];
                uint8_t r = 0xCF | s;
                if (!(s & 16)) r &= (0xF0 | (dirs_.load(std::memory_order_relaxed) & ~latchD_.load(std::memory_order_relaxed)));
                if (!(s & 32)) r &= (0xF0 | (btns_.load(std::memory_order_relaxed) & ~latchB_.load(std::memory_order_relaxed)));
                return r;
            }
            case 0xFF04: return static_cast<uint8_t>(div_ >> 8);
            case 0xFF0F: return if_ | 0xE0;
            case 0xFF4D: return cgb_ ? static_cast<uint8_t>(0x7E | (dbl_ << 7) | spd_) : 0xFF;
            case 0xFF4F: return cgb_ ? static_cast<uint8_t>(0xFE | vbk_) : 0xFF;
            case 0xFF51: case 0xFF52: case 0xFF53: case 0xFF54: return 0xFF; // só escrita
            case 0xFF55:
                // Ativo: bit 7 = 0 e blocos restantes - 1. Parado no meio: bit 7 = 1 com o que faltava.
                if (hon_) return static_cast<uint8_t>((hrem_ - 1) & 0x7F);
                return hrem_ > 0 ? static_cast<uint8_t>(0x80 | ((hrem_ - 1) & 0x7F)) : 0xFF;
            case 0xFF68: return bcps_;
            case 0xFF69: return bcp_[bcps_ & 63];
            case 0xFF6A: return ocps_;
            case 0xFF6B: return ocp_[ocps_ & 63];
            case 0xFF70: return cgb_ ? static_cast<uint8_t>(0xF8 | (sb_ & 7)) : 0xFF;
            case 0xFF26: return static_cast<uint8_t>((apu_.pw << 7) | 0x70 | apu_.on[0] | (apu_.on[1] << 1) | (apu_.on[2] << 2) | (apu_.on[3] << 3));
            case 0xFF41: {
                uint8_t mode = !(io_[0x40] & 128) ? 0 : (ly_ >= 144 ? 1 : (dot_ < 80 ? 2 : (dot_ < 252 ? 3 : 0)));
                return static_cast<uint8_t>(0x80 | (io_[0x41] & 0x78) | (ly_ == io_[0x45] ? 4 : 0) | mode);
            }
            case 0xFF44: return static_cast<uint8_t>(ly_);
            default:
                if (a >= 0xFF10 && a < 0xFF30) return static_cast<uint8_t>(io_[a - 0xFF00] | kApuReadMask[a - 0xFF10]);
                return io_[a - 0xFF00];
        }
    }
    if (a < 0xFFFF) return hram_[a - 0xFF80];
    return ie_;
}

void GbCore::wb(uint16_t a, uint8_t v) {
    if (uint8_t* wp = writePage_[a >> 12]) {
        wp[a & 0x0FFF] = v;
        return;
    }
    if (a < 0x8000) {
        if (!mbc_) return;
        if (mbc_ == 2) {
            if (a < 0x4000) {
                if (a & 0x0100) setBank((v & 15) ? (v & 15) : 1);
                else { ren_ = (v & 15) == 10; updateEramPages(); }
            }
            return;
        }
        if (mbc_ == 6) {
            // HuC1: parecido com MBC1, mas sem "modo" e com o infravermelho no lugar do liga/desliga da RAM.
            if (a < 0x2000) { huc1Ir_ = (v & 15) == 0x0E; ren_ = !huc1Ir_; updateEramPages(); }
            else if (a < 0x4000) setBank((v & 63) ? (v & 63) : 1);
            else if (a < 0x6000) { rab_ = v & 3; rabOff_ = ramBankOff(rab_); updateEramPages(); }
            return;
        }
        if (a < 0x2000) { ren_ = (v & 15) == 10; updateEramPages(); return; }
        if (mbc_ == 1) {
            if (a < 0x4000) b1_ = (v & 31) ? (v & 31) : 1;
            else if (a < 0x6000) b2_ = v & 3;
            else mode_ = v & 1;
            setBank(b1_ | (b2_ << 5));
            // Modo 1: em cartuchos de 1 MB ou mais, a área 0000-3FFF também troca de banco.
            size_t z = mode_ ? (static_cast<size_t>(b2_ << 5) * 0x4000) & romMask_ : 0;
            if (z != bank0Off_) { bank0Off_ = z; updatePages(); }
            rab_ = mode_ ? b2_ : 0;
            rabOff_ = ramBankOff(rab_);
            updateEramPages();
            return;
        }
        if (mbc_ == 3) {
            if (a < 0x4000) setBank((v & 127) ? (v & 127) : 1);
            else if (a < 0x6000) { rab_ = v; rabOff_ = ramBankOff(rab_); updateEramPages(); }
            else {
                if (rtcLatchPrev_ == 0 && v == 1) {
                    tickRtc();
                    std::memcpy(rtcLatched_, rtc_, 5);
                }
                rtcLatchPrev_ = v;
            }
            return;
        }
        if (a < 0x3000) setBank((bank_ & 256) | v);
        else if (a < 0x4000) setBank((bank_ & 255) | ((v & 1) << 8));
        else if (a < 0x6000) {
            // Cartuchos com vibração (ex.: Pokémon Pinball) usam o bit 3 para o motor, não para a RAM.
            rab_ = rumble_ ? (v & 7) : (v & 15);
            rabOff_ = ramBankOff(rab_);
            updateEramPages();
        }
        return;
    }
    if (a < 0xA000) { vram_[vbkOff_ | (a & 0x1FFF)] = v; return; }
    if (a < 0xC000) {
        if (ren_) {
            if (mbc_ == 3 && rab_ >= 8 && rab_ <= 12) {
                rtc_[rab_ - 8] = v;
                rtcLatched_[rab_ - 8] = v;
                eramDirty_ = true;
            } else if (mbc_ == 2) {
                eram_[a & 0x1FF] = v & 0x0F;
                eramDirty_ = true;
            } else if (mbc_ == 6 && huc1Ir_) {
                // modo infravermelho: escrita vai para o LED, não para a RAM
            } else if (mbc_ != 3 || rab_ < 4) {
                eram_[rabOff_ | (a & 0x1FFF)] = v;
                eramDirty_ = true;
            }
        }
        return;
    }
    if (a < 0xFE00) { wram_[(a & 0x1000) ? (sbOff_ | (a & 0xFFF)) : (a & 0xFFF)] = v; return; }
    if (a < 0xFEA0) { oam_[a - 0xFE00] = v; return; }
    if (a < 0xFF00) return;
    if (a < 0xFF80) {
        switch (a) {
            case 0xFF00: io_[0] = v & 0x30; return;
            case 0xFF04:
                // Zerar o DIV pode gerar um "tique" extra no TIMA (borda de descida do bit do timer).
                if ((io_[7] & 4) && (div_ & (1u << (kTimerShift[io_[7] & 3] - 1)))) timaInc();
                div_ = 0;
                return;
            case 0xFF07: {
                bool oldBit = (io_[7] & 4) && (div_ & (1u << (kTimerShift[io_[7] & 3] - 1)));
                bool newBit = (v & 4) && (div_ & (1u << (kTimerShift[v & 3] - 1)));
                if (oldBit && !newBit) timaInc();
                io_[7] = static_cast<uint8_t>(v | 0xF8);
                return;
            }
            case 0xFF0F: if_ = v & 31; return;
            case 0xFF02:
                io_[2] = v;
                if ((v & 0x81) == 0x81) {
                    serialActive_ = true;
                    serialCycles_ = (cgb_ && (v & 2)) ? 128 : 4096;
                } else if (!(v & 0x80)) {
                    serialActive_ = false;
                }
                return;
            case 0xFF44: return;
            case 0xFF46: {
                uint16_t base = static_cast<uint16_t>(v) << 8;
                const uint8_t* src = readPage_[base >> 12];
                if (src && !hasRomCheats_) std::memcpy(oam_, src + (base & 0x0FFF), 160);
                else for (int i = 0; i < 160; ++i) oam_[i] = rb(base + i);
                return;
            }
            case 0xFF4D: if (cgb_) spd_ = v & 1; return;
            case 0xFF4F:
                if (!cgb_) return;
                vbk_ = v & 1;
                vbkOff_ = static_cast<size_t>(vbk_) << 13;
                readPage_[0x8] = vram_ + vbkOff_;
                readPage_[0x9] = vram_ + vbkOff_ + 0x1000;
                return;
            case 0xFF51: hs_ = (hs_ & 255) | (static_cast<uint16_t>(v) << 8); return;
            case 0xFF52: hs_ = (hs_ & 0xFF00) | (v & 0xF0); return;
            case 0xFF53: hd_ = (hd_ & 255) | (static_cast<uint16_t>(v & 0x1F) << 8); return;
            case 0xFF54: hd_ = (hd_ & 0xFF00) | (v & 0xF0); return;
            case 0xFF55:
                if (!cgb_) return;
                if (hon_ && !(v & 128)) { hon_ = false; return; }
                hrem_ = (v & 127) + 1;
                if ((v & 128) && (io_[0x40] & 128)) hon_ = true;
                else {
                    // DMA geral: a CPU fica parada 8 µs por bloco de 16 bytes (32 pontos de vídeo).
                    hcopy(hrem_ * 16);
                    cyc_ += hrem_ * (32 << dbl_);
                    hrem_ = 0;
                    hon_ = false;
                }
                return;
            case 0xFF68: bcps_ = v; return;
            case 0xFF69: {
                int p = bcps_ & 63;
                bcp_[p] = v;
                int pi = p >> 1;
                bgc_[pi] = cgbColor(bcp_, pi);
                if (bcps_ & 128) bcps_ = static_cast<uint8_t>(0x80 | ((p + 1) & 63));
                return;
            }
            case 0xFF6A: ocps_ = v; return;
            case 0xFF6B: {
                int p = ocps_ & 63;
                ocp_[p] = v;
                int pi = p >> 1;
                obc_[pi] = cgbColor(ocp_, pi);
                if (ocps_ & 128) ocps_ = static_cast<uint8_t>(0x80 | ((p + 1) & 63));
                return;
            }
            case 0xFF70:
                if (!cgb_) return;
                sb_ = (v & 7) ? (v & 7) : 1;
                sbOff_ = static_cast<size_t>(sb_) << 12;
                readPage_[0xD] = wram_ + sbOff_;
                writePage_[0xD] = wram_ + sbOff_;
                return;
            case 0xFF40: {
                bool wasOn = (io_[0x40] & 128) != 0;
                bool nowOn = (v & 128) != 0;
                if (!nowOn) { ly_ = 0; wly_ = 0; dot_ = 0; }
                else if (!wasOn) {
                    ly_ = 0; wly_ = 0; dot_ = 0;
                    if ((io_[0x41] & 64) && ly_ == io_[0x45]) if_ |= 2;
                }
                break;
            }
            case 0xFF45:
                io_[0x45] = v;
                if ((io_[0x40] & 128) && (io_[0x41] & 64) && ly_ == v) if_ |= 2;
                return;
        }
        if (a >= 0xFF10 && a < 0xFF26 && !apu_.pw) {
            // Com o som desligado (NR52 bit 7 = 0) os registradores ignoram escrita;
            // no Game Boy clássico só os contadores de duração continuam aceitando.
            if (!cgb_ && (a == 0xFF11 || a == 0xFF16 || a == 0xFF1B || a == 0xFF20)) apuW(a, v);
            return;
        }
        io_[a - 0xFF00] = v;
        if (a >= 0xFF10 && a < 0xFF30) apuW(a, v);
        return;
    }
    if (a < 0xFFFF) { hram_[a - 0xFF80] = v; return; }
    ie_ = v;
}

uint16_t GbCore::g16(int p) const {
    if (p == 0) return (static_cast<uint16_t>(r_[0]) << 8) | r_[1];
    if (p == 1) return (static_cast<uint16_t>(r_[2]) << 8) | r_[3];
    if (p == 2) return hl();
    return sp_;
}

void GbCore::s16(int p, uint16_t v) {
    if (p == 3) sp_ = v;
    else { r_[p * 2] = static_cast<uint8_t>(v >> 8); r_[p * 2 + 1] = static_cast<uint8_t>(v & 255); }
}

uint8_t GbCore::f8() {
    cyc_ += 4;
    const uint8_t* p = readPage_[pc_ >> 12];
    uint8_t v = __builtin_expect(p != nullptr && !hasRomCheats_, 1) ? p[pc_ & 0x0FFF] : rb(pc_);
    pc_ = static_cast<uint16_t>(pc_ + 1);
    return v;
}

void GbCore::push(uint16_t v) {
    cyc_ += 4;
    sp_ = static_cast<uint16_t>(sp_ - 1);
    wr(sp_, static_cast<uint8_t>(v >> 8));
    sp_ = static_cast<uint16_t>(sp_ - 1);
    wr(sp_, static_cast<uint8_t>(v & 255));
}

uint16_t GbCore::pop() {
    uint8_t l = rd(sp_);
    sp_ = static_cast<uint16_t>(sp_ + 1);
    uint8_t h = rd(sp_);
    sp_ = static_cast<uint16_t>(sp_ + 1);
    return static_cast<uint16_t>(l) | (static_cast<uint16_t>(h) << 8);
}

bool GbCore::cc(int i) const {
    if (i == 0) return !z_;
    if (i == 1) return z_ != 0;
    if (i == 2) return !c_;
    return c_ != 0;
}

void GbCore::alu(int o, uint8_t v) {
    uint8_t a = r_[7];
    int r = 0;
    n_ = 0;
    switch (o) {
        case 0: r = a + v; h_ = ((a & 15) + (v & 15) > 15) ? 1 : 0; c_ = (r > 255) ? 1 : 0; break;
        case 1: { uint8_t k = c_; r = a + v + k; h_ = ((a & 15) + (v & 15) + k > 15) ? 1 : 0; c_ = (r > 255) ? 1 : 0; break; }
        case 2: case 7: r = a - v; n_ = 1; h_ = ((a & 15) < (v & 15)) ? 1 : 0; c_ = (r < 0) ? 1 : 0; break;
        case 3: { uint8_t k = c_; r = a - v - k; n_ = 1; h_ = ((a & 15) < (v & 15) + k) ? 1 : 0; c_ = (r < 0) ? 1 : 0; break; }
        case 4: r = a & v; h_ = 1; c_ = 0; break;
        case 5: r = a ^ v; h_ = 0; c_ = 0; break;
        case 6: r = a | v; h_ = 0; c_ = 0; break;
    }
    z_ = ((r & 255) == 0) ? 1 : 0;
    if (o != 7) r_[7] = static_cast<uint8_t>(r & 255);
}

void GbCore::cb() {
    uint8_t op = f8();
    int r = op & 7, y = (op >> 3) & 7, x = op >> 6;
    uint8_t v = g(r);
    if (x == 0) {
        uint8_t k;
        switch (y) {
            case 0: c_ = v >> 7; v = static_cast<uint8_t>((v << 1) | c_); break;
            case 1: c_ = v & 1; v = static_cast<uint8_t>((v >> 1) | (c_ << 7)); break;
            case 2: k = c_; c_ = v >> 7; v = static_cast<uint8_t>((v << 1) | k); break;
            case 3: k = c_; c_ = v & 1; v = static_cast<uint8_t>((v >> 1) | (k << 7)); break;
            case 4: c_ = v >> 7; v = static_cast<uint8_t>(v << 1); break;
            case 5: c_ = v & 1; v = static_cast<uint8_t>((v >> 1) | (v & 128)); break;
            case 6: v = static_cast<uint8_t>((v << 4) | (v >> 4)); c_ = 0; break;
            case 7: c_ = v & 1; v >>= 1; break;
        }
        z_ = (v == 0) ? 1 : 0; n_ = 0; h_ = 0;
        s(r, v);
    } else if (x == 1) {
        z_ = !((v >> y) & 1) ? 1 : 0; n_ = 0; h_ = 1;
    } else if (x == 2) {
        s(r, static_cast<uint8_t>(v & ~(1 << y)));
    } else {
        s(r, static_cast<uint8_t>(v | (1 << y)));
    }
}

int GbCore::step() {
    cyc_ = 0;
    uint8_t en = eiP_;
    eiP_ = 0;
    if (halted_) {
        if (ie_ & if_ & 31) halted_ = false;
        else return 4;
    }
    if (ime_ && (ie_ & if_ & 31)) {
        for (int i = 0; i < 5; ++i) {
            if (ie_ & if_ & (1 << i)) {
                ime_ = 0;
                if_ &= ~(1 << i);
                push(pc_);
                pc_ = static_cast<uint16_t>(0x40 + i * 8);
                return 20;
            }
        }
    }
    uint8_t op = f8();
    int x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;
    if (x == 1) {
        if (op == 0x76) halted_ = true;
        else s(y, g(z));
    } else if (x == 2) {
        alu(y, g(z));
    } else if (x == 0) {
        switch (z) {
            case 0:
                if (y == 1) { uint16_t n = f16(); wr(n, sp_ & 255); wr(n + 1, sp_ >> 8); }
                else if (y == 2) { f8(); if (cgb_ && spd_) {
                    // Troca de velocidade do GBC: a CPU fica parada 2050 M-ciclos (8200 T-ciclos) e o DIV não anda.
                    flushPending();
                    dbl_ ^= 1;
                    spd_ = 0;
                    budget_ = 0;
                    cyc_ += 8200;
                    tSync_ += 8200;
                } }
                else if (y >= 3) { int8_t e = static_cast<int8_t>(f8()); if (y == 3 || cc(y - 4)) { pc_ = static_cast<uint16_t>(pc_ + e); cyc_ += 4; } }
                break;
            case 1:
                if (q == 0) s16(p, f16());
                else { uint16_t h = hl(), v = g16(p); uint32_t r = h + v; n_ = 0; h_ = ((h & 0xFFF) + (v & 0xFFF) > 0xFFF) ? 1 : 0; c_ = (r > 0xFFFF) ? 1 : 0; s16(2, static_cast<uint16_t>(r)); cyc_ += 4; }
                break;
            case 2: {
                uint16_t a = (p == 0) ? ((static_cast<uint16_t>(r_[0]) << 8) | r_[1]) : (p == 1) ? ((static_cast<uint16_t>(r_[2]) << 8) | r_[3]) : hl();
                if (q == 0) wr(a, r_[7]);
                else r_[7] = rd(a);
                if (p >= 2) s16(2, static_cast<uint16_t>(hl() + (p == 2 ? 1 : -1)));
                break;
            }
            case 3: s16(p, static_cast<uint16_t>(g16(p) + (q ? -1 : 1))); cyc_ += 4; break;
            case 4: { uint8_t v = g(y), r = static_cast<uint8_t>(v + 1); z_ = (r == 0) ? 1 : 0; n_ = 0; h_ = ((v & 15) == 15) ? 1 : 0; s(y, r); break; }
            case 5: { uint8_t v = g(y), r = static_cast<uint8_t>(v - 1); z_ = (r == 0) ? 1 : 0; n_ = 1; h_ = ((v & 15) == 0) ? 1 : 0; s(y, r); break; }
            case 6: s(y, f8()); break;
            case 7: {
                uint16_t a = r_[7];
                uint8_t k;
                switch (y) {
                    case 0: c_ = static_cast<uint8_t>(a >> 7); a = ((a << 1) | c_) & 255; z_ = n_ = h_ = 0; break;
                    case 1: c_ = static_cast<uint8_t>(a & 1); a = (a >> 1) | (c_ << 7); z_ = n_ = h_ = 0; break;
                    case 2: k = c_; c_ = static_cast<uint8_t>(a >> 7); a = ((a << 1) | k) & 255; z_ = n_ = h_ = 0; break;
                    case 3: k = c_; c_ = static_cast<uint8_t>(a & 1); a = (a >> 1) | (k << 7); z_ = n_ = h_ = 0; break;
                    case 4:
                        if (!n_) { if (c_ || a > 0x99) { a += 0x60; c_ = 1; } if (h_ || (a & 15) > 9) a += 6; }
                        else { if (c_) a -= 0x60; if (h_) a -= 6; }
                        a &= 255; z_ = (a == 0) ? 1 : 0; h_ = 0; break;
                    case 5: a ^= 255; n_ = 1; h_ = 1; break;
                    case 6: n_ = 0; h_ = 0; c_ = 1; break;
                    case 7: n_ = 0; h_ = 0; c_ ^= 1; break;
                }
                r_[7] = static_cast<uint8_t>(a & 255);
            }
        }
    } else {
        switch (z) {
            case 0:
                if (y < 4) { cyc_ += 4; if (cc(y)) { pc_ = pop(); cyc_ += 4; } }
                else if (y == 4) wr(0xFF00 + f8(), r_[7]);
                else if (y == 6) r_[7] = rd(0xFF00 + f8());
                else {
                    int8_t e = static_cast<int8_t>(f8());
                    int r = sp_ + e;
                    h_ = (((sp_ & 15) + (e & 15)) > 15) ? 1 : 0;
                    c_ = (((sp_ & 255) + (e & 255)) > 255) ? 1 : 0;
                    z_ = 0; n_ = 0;
                    if (y == 5) { sp_ = static_cast<uint16_t>(r); cyc_ += 8; }
                    else { s16(2, static_cast<uint16_t>(r)); cyc_ += 4; }
                }
                break;
            case 1:
                if (q == 0) {
                    uint16_t v = pop();
                    if (p == 3) { r_[7] = static_cast<uint8_t>(v >> 8); setF(static_cast<uint8_t>(v & 0xF0)); }
                    else s16(p, v);
                } else if (p == 0) { pc_ = pop(); cyc_ += 4; }
                else if (p == 1) { pc_ = pop(); ime_ = 1; cyc_ += 4; }
                else if (p == 2) pc_ = hl();
                else { sp_ = hl(); cyc_ += 4; }
                break;
            case 2:
                if (y < 4) { uint16_t n = f16(); if (cc(y)) { pc_ = n; cyc_ += 4; } }
                else if (y == 4) wr(0xFF00 + r_[1], r_[7]);
                else if (y == 5) wr(f16(), r_[7]);
                else if (y == 6) r_[7] = rd(0xFF00 + r_[1]);
                else r_[7] = rd(f16());
                break;
            case 3:
                if (y == 0) { pc_ = f16(); cyc_ += 4; }
                else if (y == 1) cb();
                else if (y == 6) { ime_ = 0; en = 0; } // DI logo depois de EI cancela o EI pendente
                else if (y == 7) eiP_ = 1;
                break;
            case 4: if (y < 4) { uint16_t n = f16(); if (cc(y)) { push(pc_); pc_ = n; } } break;
            case 5: if (q == 0) push(p == 3 ? ((static_cast<uint16_t>(r_[7]) << 8) | getF()) : g16(p)); else if (p == 0) { uint16_t n = f16(); push(pc_); pc_ = n; } break;
            case 6: alu(y, f8()); break;
            case 7: push(pc_); pc_ = static_cast<uint16_t>(y * 8); break;
        }
    }
    if (en) ime_ = 1;
    return cyc_;
}

void GbCore::hcopy(int n) {
    // HDMA/GDMA do GBC: copia em blocos de 16 bytes. Os blocos são alinhados, então nunca cruzam
    // uma página de 4 KB nem o fim da VRAM: dá para copiar o bloco inteiro de uma vez.
    while (n > 0) {
        const uint8_t* src = readPage_[hs_ >> 12];
        if (__builtin_expect(src != nullptr && !hasRomCheats_ && (hs_ & 15) == 0 && (hd_ & 15) == 0 && n >= 16, 1)) {
            std::memcpy(vram_ + (vbkOff_ | (hd_ & 0x1FFF)), src + (hs_ & 0x0FFF), 16);
            hs_ = static_cast<uint16_t>(hs_ + 16);
            hd_ = static_cast<uint16_t>((hd_ + 16) & 0x1FFF);
            n -= 16;
            continue;
        }
        vram_[vbkOff_ | (hd_ & 0x1FFF)] = rb(hs_);
        hs_ = static_cast<uint16_t>(hs_ + 1);
        hd_ = static_cast<uint16_t>((hd_ + 1) & 0x1FFF);
        --n;
    }
}

void GbCore::lineDMG(int y) {
    uint8_t L = io_[0x40], pal = io_[0x47];
    int o = y * 160;
    // Sprites da linha primeiro: sem sprite, o fundo não precisa guardar o índice de cor de cada ponto.
    const int h = (L & 4) ? 16 : 8;
    int n = 0;
    if (L & 2) {
        for (int i = 0; i < 160 && n < 10; i += 4) {
            const int sy = static_cast<int>(oam_[i]) - 16;
            if (y >= sy && y < sy + h) oamL_[n++] = static_cast<uint8_t>(i);
        }
    }
    const bool needIdx = n > 0;
    uint32_t bgPal4[4] = {
        dmgPal_[pal & 3],
        dmgPal_[(pal >> 2) & 3],
        dmgPal_[(pal >> 4) & 3],
        dmgPal_[(pal >> 6) & 3]
    };
    if (L & 1) {
        int wy = io_[0x4A], wx = io_[0x4B] - 7, scy = io_[0x42], scx = io_[0x43];
        bool uw = (L & 32) && y >= wy && wx < 160;
        int bgEnd = uw ? (wx <= 0 ? 0 : wx) : 160;
        int mW = (L & 64) ? 0x1C00 : 0x1800, mB = (L & 8) ? 0x1C00 : 0x1800;
        bool t16 = (L & 16) != 0;

        auto renderDmgSpan = [&](int xStart, int xEnd, int mapRow, int rowOff, int xOffset, bool wrap256) {
            int x = xStart;
            while (x < xEnd) {
                int px = wrap256 ? ((x + xOffset) & 255) : (x - xOffset);
                const uint8_t t = vram_[mapRow + (px >> 3)];
                const int ta = (t16 ? t * 16 : 0x1000 + static_cast<int8_t>(t) * 16) + rowOff;
                const int startBit = px & 7;
                uint32_t bits = tileRow(vram_[ta], vram_[ta + 1], false) >> (startBit * 2);
                int chunk = 8 - startBit;
                if (chunk > xEnd - x) chunk = xEnd - x;
                uint32_t* __restrict out = fb_ + o + x;
                if (needIdx) {
                    for (int k = 0; k < chunk; ++k, bits >>= 2) {
                        bgi_[x + k] = static_cast<uint8_t>(bits & 3);
                        out[k] = bgPal4[bits & 3];
                    }
                } else {
                    for (int k = 0; k < chunk; ++k, bits >>= 2) out[k] = bgPal4[bits & 3];
                }
                x += chunk;
            }
        };

        if (bgEnd > 0) {
            int py = (y + scy) & 255;
            renderDmgSpan(0, bgEnd, mB + (py >> 3) * 32, (py & 7) * 2, scx, true);
        }
        if (bgEnd < 160) {
            int py = wly_;
            renderDmgSpan(bgEnd, 160, mW + (py >> 3) * 32, (py & 7) * 2, wx, false);
        }
    } else {
        if (needIdx) std::memset(bgi_, 0, 160);
        std::fill(fb_ + o, fb_ + o + 160, dmgPal_[0]);
    }
    if (needIdx) {
        if (n > 1) {
            for (int j = 1; j < n; ++j) {
                uint8_t key = oamL_[j], kx = oam_[key + 1];
                int m = j - 1;
                // Ordem de prioridade do Game Boy clássico: menor X primeiro; empate, menor índice na OAM.
                while (m >= 0 && (oam_[oamL_[m] + 1] > kx || (oam_[oamL_[m] + 1] == kx && oamL_[m] > key))) {
                    oamL_[m + 1] = oamL_[m];
                    --m;
                }
                oamL_[m + 1] = key;
            }
        }
        uint8_t sp0 = io_[0x48], sp1 = io_[0x49];
        uint32_t spPal[2][4] = {
            {dmgPal_[sp0 & 3], dmgPal_[(sp0 >> 2) & 3], dmgPal_[(sp0 >> 4) & 3], dmgPal_[(sp0 >> 6) & 3]},
            {dmgPal_[sp1 & 3], dmgPal_[(sp1 >> 2) & 3], dmgPal_[(sp1 >> 4) & 3], dmgPal_[(sp1 >> 6) & 3]}
        };
        // Do sprite de maior prioridade para o de menor: o primeiro pixel não transparente "ganha" o ponto,
        // mesmo que depois fique escondido atrás do fundo (bit de prioridade). Assim um sprite de prioridade
        // menor não aparece por baixo dele.
        uint8_t taken[160];
        std::memset(taken, 0, sizeof(taken));
        for (int j = 0; j < n; ++j) {
            int i = oamL_[j], sy = static_cast<int>(oam_[i]) - 16, sx = static_cast<int>(oam_[i + 1]) - 8;
            uint8_t fl = oam_[i + 3];
            int row = y - sy;
            if (fl & 64) row = h - 1 - row;
            uint8_t t = (h == 16) ? (oam_[i + 2] & 0xFE) : oam_[i + 2];
            int ta = t * 16 + row * 2;
            uint32_t bits = tileRow(vram_[ta], vram_[ta + 1], (fl & 32) != 0);
            if (!bits || sx <= -8 || sx >= 160) continue;
            const uint32_t* palRow = spPal[(fl >> 4) & 1];
            const bool bgP = (fl & 128) != 0;
            const int k0 = sx < 0 ? -sx : 0;
            const int k1 = sx > 152 ? 160 - sx : 8;
            bits >>= k0 * 2;
            for (int k = k0; k < k1; ++k, bits >>= 2) {
                const int xx = sx + k;
                const uint32_t ci = bits & 3;
                if (!ci || taken[xx]) continue;
                taken[xx] = 1;
                if (bgP && bgi_[xx]) continue;
                fb_[o + xx] = palRow[ci];
            }
        }
    }
}

void GbCore::lineCGB(int y) {
    const uint8_t L = io_[0x40];
    uint32_t* __restrict out = fb_ + y * 160;
    const int wy = io_[0x4A], wx = io_[0x4B] - 7, scy = io_[0x42], scx = io_[0x43];
    const bool uw = (L & 32) && y >= wy && wx < 160;
    const int bgEnd = uw ? (wx <= 0 ? 0 : wx) : 160;
    const int mW = (L & 64) ? 0x1C00 : 0x1800, mB = (L & 8) ? 0x1C00 : 0x1800;
    const bool t16 = (L & 16) != 0, bgOn = (L & 1) != 0;

    // Primeiro procura os sprites da linha: se não houver nenhum, o fundo não precisa guardar
    // cor/prioridade de cada ponto (economiza ~320 escritas por linha em celular fraco).
    int n = 0;
    const int h = (L & 4) ? 16 : 8;
    if (L & 2) {
        for (int i = 0; i < 160 && n < 10; i += 4) {
            const int sy = static_cast<int>(oam_[i]) - 16;
            if (y >= sy && y < sy + h) oamL_[n++] = static_cast<uint8_t>(i);
        }
    }
    const bool needAttr = n > 0;
    // bgi_[x]: bits 0-1 = cor do fundo (0..3), bit 2 = prioridade do fundo (atributo bit 7).
    uint8_t* __restrict bgm = bgi_;

    auto renderCgbSpan = [&](int x, int xEnd, int mapRow, int pyTile, int xOffset, bool wrap256) {
        while (x < xEnd) {
            const int px = wrap256 ? ((x + xOffset) & 255) : (x - xOffset);
            const int mi = mapRow + (px >> 3);
            const uint8_t t = vram_[mi];
            const uint8_t at = vram_[0x2000 | mi];
            const uint32_t* __restrict pal = &bgc_[(at & 7) * 4];
            const int row = (at & 64) ? (7 - pyTile) : pyTile;
            const int ta = (t16 ? t * 16 : 0x1000 + static_cast<int8_t>(t) * 16) + row * 2 + ((at & 8) ? 0x2000 : 0);
            const int startBit = px & 7;
            uint32_t bits = tileRow(vram_[ta], vram_[ta + 1], (at & 32) != 0) >> (startBit * 2);
            int chunk = 8 - startBit;
            if (chunk > xEnd - x) chunk = xEnd - x;
            uint32_t* __restrict o = out + x;
            if (needAttr) {
                const uint8_t pri = (at & 128) ? 4 : 0;
                uint8_t* __restrict m = bgm + x;
                for (int k = 0; k < chunk; ++k, bits >>= 2) {
                    const uint32_t ci = bits & 3;
                    o[k] = pal[ci];
                    m[k] = static_cast<uint8_t>(ci | pri);
                }
            } else {
                for (int k = 0; k < chunk; ++k, bits >>= 2) o[k] = pal[bits & 3];
            }
            x += chunk;
        }
    };

    if (bgEnd > 0) {
        const int py = (y + scy) & 255;
        renderCgbSpan(0, bgEnd, mB + (py >> 3) * 32, py & 7, scx, true);
    }
    if (bgEnd < 160) {
        const int py = wly_;
        renderCgbSpan(bgEnd, 160, mW + (py >> 3) * 32, py & 7, wx, false);
    }
    if (!needAttr) return;

    // No GBC a prioridade entre sprites é só pela ordem na OAM (sem ordenar por X).
    uint8_t taken[160];
    std::memset(taken, 0, sizeof(taken));
    for (int j = 0; j < n; ++j) {
        const int i = oamL_[j], sy = static_cast<int>(oam_[i]) - 16, sx = static_cast<int>(oam_[i + 1]) - 8;
        if (sx <= -8 || sx >= 160) continue;
        const uint8_t fl = oam_[i + 3];
        int row = y - sy;
        if (fl & 64) row = h - 1 - row;
        const uint8_t t = (h == 16) ? (oam_[i + 2] & 0xFE) : oam_[i + 2];
        const int ta = t * 16 + row * 2 + ((fl & 8) ? 0x2000 : 0);
        uint32_t bits = tileRow(vram_[ta], vram_[ta + 1], (fl & 32) != 0);
        if (!bits) continue;
        const uint32_t* __restrict pal = &obc_[(fl & 7) * 4];
        const bool flP = (fl & 128) != 0;
        const int k0 = sx < 0 ? -sx : 0;
        const int k1 = sx > 152 ? 160 - sx : 8;
        bits >>= k0 * 2;
        for (int k = k0; k < k1; ++k, bits >>= 2) {
            const int xx = sx + k;
            const uint32_t ci = bits & 3;
            if (!ci || taken[xx]) continue;
            taken[xx] = 1;
            const uint8_t m = bgm[xx];
            if (bgOn && (m & 3) && ((m & 4) || flP)) continue;
            out[xx] = pal[ci];
        }
    }
}

int GbCore::swCalc() {
    uint8_t s = io_[0x10];
    int d = apu_.sf >> (s & 7);
    int n = (s & 8) ? (apu_.sf - d) : (apu_.sf + d);
    if (n > 2047) apu_.on[0] = 0;
    return n;
}

void GbCore::trig(int c) {
    apu_.on[c] = 1;
    if (!apu_.len[c]) apu_.len[c] = (c == 2) ? 256 : 64;
    if (c == 2) {
        if (!(io_[0x1A] & 128)) apu_.on[2] = 0;
    } else {
        uint8_t r = io_[kNrx2[c]];
        apu_.vol[c] = r >> 4;
        apu_.envT[c] = (r & 7) ? (r & 7) : 8;
        if (!(r & 0xF8)) apu_.on[c] = 0;
    }
    if (c == 0) {
        uint8_t s = io_[0x10];
        apu_.sf = ((io_[0x14] & 7) << 8) | io_[0x13];
        apu_.swT = ((s >> 4) & 7) ? ((s >> 4) & 7) : 8;
        apu_.swOn = ((s >> 4) & 7) || (s & 7);
        if (s & 7) swCalc();
    }
    if (c == 3) apu_.lf = 0x7FFF;
    apu_.ph[c] = 0.0f;
}

void GbCore::apuW(uint16_t a, uint8_t v) {
    if (a == 0xFF26) {
        uint8_t was = apu_.pw;
        apu_.pw = (v >> 7) & 1;
        if (!apu_.pw && was) {
            // Desligar o som zera NR10-NR51 (a RAM de onda fica). No GBC os contadores de duração também zeram.
            std::memset(apu_.on, 0, 4);
            std::memset(io_ + 0x10, 0, 0x16);
            if (cgb_) std::memset(apu_.len, 0, sizeof(apu_.len));
        } else if (apu_.pw && !was) {
            apu_.fs = 0;
        }
        return;
    }
    if (a == 0xFF11) apu_.len[0] = 64 - (v & 63);
    else if (a == 0xFF16) apu_.len[1] = 64 - (v & 63);
    else if (a == 0xFF1B) apu_.len[2] = 256 - v;
    else if (a == 0xFF20) apu_.len[3] = 64 - (v & 63);
    else if (a == 0xFF12 || a == 0xFF17 || a == 0xFF21) { if (!(v & 0xF8)) apu_.on[a == 0xFF12 ? 0 : (a == 0xFF17 ? 1 : 3)] = 0; }
    else if (a == 0xFF1A) { if (!(v & 128)) apu_.on[2] = 0; }
    else if ((a == 0xFF14 || a == 0xFF19 || a == 0xFF1E || a == 0xFF23) && (v & 128)) {
        trig(a == 0xFF14 ? 0 : (a == 0xFF19 ? 1 : (a == 0xFF1E ? 2 : 3)));
    }
}

void GbCore::seq() {
    int k = apu_.fs;
    apu_.fs = (k + 1) & 7;
    if (!(k & 1)) {
        for (int c = 0; c < 4; ++c) {
            if (apu_.len[c] > 0 && (io_[kNrx4[c]] & 64) && --apu_.len[c] == 0) apu_.on[c] = 0;
        }
    }
    if (k == 2 || k == 6) {
        if (--apu_.swT <= 0) {
            uint8_t s = io_[0x10];
            apu_.swT = ((s >> 4) & 7) ? ((s >> 4) & 7) : 8;
            if (apu_.swOn && ((s >> 4) & 7)) {
                int n = swCalc();
                if (n <= 2047 && (s & 7)) {
                    apu_.sf = n;
                    io_[0x13] = static_cast<uint8_t>(n & 255);
                    io_[0x14] = static_cast<uint8_t>((io_[0x14] & 0xF8) | (n >> 8));
                    swCalc();
                }
            }
        }
    }
    if (k == 7) {
        constexpr int envC[3] = {0, 1, 3};
        for (int c : envC) {
            uint8_t r = io_[kNrx2[c]];
            int p = r & 7;
            if (p && apu_.on[c] && --apu_.envT[c] <= 0) {
                apu_.envT[c] = p;
                if (r & 8) { if (apu_.vol[c] < 15) apu_.vol[c]++; }
                else if (apu_.vol[c] > 0) apu_.vol[c]--;
            }
        }
    }
}

void GbCore::gen(AudioEngine* audio, const AudioFrameParams& ap) {
    float o0 = 0.0f, o1 = 0.0f, o2 = 0.0f, o3 = 0.0f;
    if (apu_.pw) {
        if (apu_.on[0]) {
            int x = ((io_[0x14] & 7) << 8) | io_[0x13];
            float inc = ap.invS1 * invPeriod_[x];
            if (inc < 0.5f) {
                const float ph0 = apu_.ph[0];
                float ph = ph0 + inc;
                if (ph >= 1.0f) ph -= 1.0f;
                apu_.ph[0] = ph;
                o0 = (inc > 0.0f ? dutyAvg(kDuty[io_[0x11] >> 6], ph0, inc) : static_cast<float>(kDuty[io_[0x11] >> 6][static_cast<int>(ph * 8.0f) & 7]))
                     * (apu_.vol[0] / 15.0f);
            }
        }
        if (apu_.on[1]) {
            int x = ((io_[0x19] & 7) << 8) | io_[0x18];
            float inc = ap.invS1 * invPeriod_[x];
            if (inc < 0.5f) {
                const float ph0 = apu_.ph[1];
                float ph = ph0 + inc;
                if (ph >= 1.0f) ph -= 1.0f;
                apu_.ph[1] = ph;
                o1 = (inc > 0.0f ? dutyAvg(kDuty[io_[0x16] >> 6], ph0, inc) : static_cast<float>(kDuty[io_[0x16] >> 6][static_cast<int>(ph * 8.0f) & 7]))
                     * (apu_.vol[1] / 15.0f);
            }
        }
        if (apu_.on[2]) {
            int x = ((io_[0x1E] & 7) << 8) | io_[0x1D];
            float inc = ap.invS2 * invPeriod_[x];
            if (inc < 0.5f) {
                float ph = apu_.ph[2] + inc;
                if (ph >= 1.0f) ph -= 1.0f;
                apu_.ph[2] = ph;
                int i = static_cast<int>(ph * 32.0f) & 31;
                uint8_t b = io_[0x30 + (i >> 1)];
                int s = (i & 1) ? (b & 15) : (b >> 4);
                int sh = (io_[0x1C] >> 5) & 3;
                o2 = sh ? ((s >> (sh - 1)) / 15.0f) : 0.0f;
            }
        }
        if (apu_.on[3]) {
            uint8_t w = io_[0x22];
            float div = (w & 7) ? static_cast<float>(w & 7) : 0.5f;
            float ph = apu_.ph[3] + ap.invS3 / div / static_cast<float>(1 << ((w >> 4) + 1));
            if (ph >= 4.0f) ph -= static_cast<int>(ph);
            while (ph >= 1.0f) {
                ph -= 1.0f;
                uint16_t x = (apu_.lf ^ (apu_.lf >> 1)) & 1;
                apu_.lf = (apu_.lf >> 1) | (x << 14);
                if (w & 8) apu_.lf = (apu_.lf & ~64) | (x << 6);
            }
            apu_.ph[3] = ph;
            o3 = (~apu_.lf & 1) * (apu_.vol[3] / 15.0f);
        }
    }
    uint8_t p = io_[0x25], n = io_[0x24];
    float l = 0.0f, r = 0.0f;
    if (p & 1) r += o0; if (p & 2) r += o1; if (p & 4) r += o2; if (p & 8) r += o3;
    if (p & 16) l += o0; if (p & 32) l += o1; if (p & 64) l += o2; if (p & 128) l += o3;
    l *= (((n >> 4) & 7) + 1) * 0.01875f * ap.vol;
    r *= ((n & 7) + 1) * 0.01875f * ap.vol;
    hp0_ += (l - hp0_) * 0.002f;
    hp1_ += (r - hp1_) * 0.002f;
    float sampleL = l - hp0_, sampleR = r - hp1_;
    if (audioFilter_ != 2) {
        const float alpha = (audioFilter_ == 1) ? 0.48f : 0.80f; // 0=Nítido (~11kHz), 1=Suave (~5kHz)
        lp0_ += (sampleL - lp0_) * alpha;
        lp1_ += (sampleR - lp1_) * alpha;
        sampleL = lp0_;
        sampleR = lp1_;
    }
    audio->pushSample(sampleL, sampleR);
    if (ap.lowQ) audio->pushSample(sampleL, sampleR);
}

void GbCore::timaInc() {
    if (io_[5] == 255) { io_[5] = io_[6]; if_ |= 4; }
    else io_[5]++;
}

void GbCore::tickTimer(int c) {
    // O TIMA anda junto com o DIV (borda de descida de um bit do contador interno),
    // então zerar o DIV ou mudar o TAC afeta o timer igual ao aparelho de verdade.
    uint32_t old = div_;
    uint32_t now = old + static_cast<uint32_t>(c);
    div_ = static_cast<uint16_t>(now);
    uint8_t t = io_[7];
    if (t & 4) {
        unsigned sh = kTimerShift[t & 3];
        uint32_t ticks = (now >> sh) - (old >> sh);
        while (ticks--) timaInc();
    }
}

void GbCore::syncTimer(int upTo) {
    int n = upTo - tSync_;
    if (n > 0) { tickTimer(n); tSync_ = upTo; }
}

int GbCore::calcBudget() const {
    // Quantos ciclos de CPU podem passar antes do próximo evento do hardware (contados em "pontos" de vídeo).
    int b = 8192 - apu_.fc;
    if (curAp_.active) {
        const int a = (curAp_.cpsFx - ak_ + 0xFFFF) >> 16;
        if (a < b) b = a;
    }
    if (io_[0x40] & 128) {
        const int d = (dot_ < 252) ? (252 - dot_) : (456 - dot_);
        if (d < b) b = d;
    }
    if (serialActive_ && serialCycles_ < b) b = serialCycles_;
    b <<= dbl_;
    if (io_[7] & 4) {
        const int per = kTimerPeriods[io_[7] & 3];
        const int t = per - (div_ & (per - 1));
        if (t < b) b = t;
    }
    return b < 1 ? 1 : b;
}

void GbCore::adv(int c, int timerCycles) {
    const bool skipRender = curSkip_;
    AudioEngine* audio = curAudio_;
    const AudioFrameParams& ap = curAp_;
    int cp = c >> dbl_;
    apu_.fc += cp;
    if (apu_.fc >= 8192) { apu_.fc -= 8192; seq(); }
    if (ap.active) {
        ak_ += cp << 16;
        while (ak_ >= ap.cpsFx) {
            ak_ -= ap.cpsFx;
            gen(audio, ap);
        }
    }
    {
        const int tc = timerCycles;
        if (tc > 0) {
            // Timer desligado (o caso mais comum): só o DIV anda.
            if (io_[7] & 4) tickTimer(tc);
            else div_ = static_cast<uint16_t>(div_ + tc);
        }
    }
    if (__builtin_expect(serialActive_, 0)) {
        serialCycles_ -= cp;
        if (serialCycles_ <= 0) {
            serialActive_ = false;
            if (linkPeer_ && (linkPeer_->io_[2] & 0x80)) {
                uint8_t myB = io_[1];
                uint8_t peerB = linkPeer_->io_[1];
                io_[1] = peerB;
                linkPeer_->io_[1] = myB;
                io_[2] &= 0x7F;
                linkPeer_->io_[2] &= 0x7F;
                linkPeer_->serialActive_ = false;
                if_ |= 8;
                linkPeer_->if_ |= 8;
            } else {
                io_[1] = 0xFF;
                io_[2] &= 0x7F;
                if_ |= 8;
            }
        }
    }
    if (!(io_[0x40] & 128)) return;
    const int prevDot = dot_;
    dot_ += cp;
    // Caminho rápido: a maioria das instruções não cruza o início do HBlank (ponto 252) nem o fim da linha.
    if (__builtin_expect(dot_ < 252 || (prevDot >= 252 && dot_ < 456), 1)) return;
    if (prevDot < 252 && ly_ < 144) {
        if (!skipRender) {
            if (cgb_) lineCGB(ly_);
            else lineDMG(ly_);
        }
        uint8_t L = io_[0x40];
        if ((L & 32) && (cgb_ || (L & 1)) && ly_ >= io_[0x4A] && (static_cast<int>(io_[0x4B]) - 7) < 160) {
            ++wly_;
        }
        if (__builtin_expect(hon_, 0)) {
            hcopy(16);
            if (--hrem_ <= 0) hon_ = false;
            // A CPU fica parada enquanto o bloco é copiado (32 pontos de vídeo).
            if (!halted_) hdmaStall_ += 32 << dbl_;
        }
        if (io_[0x41] & 8) if_ |= 2;
    }
    if (dot_ >= 456) {
        dot_ -= 456;
        ly_++;
        if (ly_ == 144) {
            if_ |= 1;
            if (io_[0x41] & 16) if_ |= 2;
        } else if (ly_ > 153) {
            ly_ = 0;
            wly_ = 0;
        }
        if (ly_ < 144 && (io_[0x41] & 32)) if_ |= 2;
        if ((io_[0x41] & 64) && ly_ == io_[0x45]) if_ |= 2;
    }
}

GbCore::AudioFrameParams GbCore::buildAudioParams(AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQuality) const {
    AudioFrameParams ap;
    if (audio && !mute && vol > 0.0f) {
        ap.active = true;
        ap.lowQ = lowAudioQuality;
        ap.vol = vol;
        float sr = static_cast<float>(audio->sampleRate()) * (lowAudioQuality ? 0.5f : 1.0f);
        if (sr <= 0.0f) sr = 44100.0f;
        float cps = (4194304.0f / sr) * static_cast<float>(ffMul > 1 ? ffMul : 1);
        // Controle fino de ritmo: o buffer fica perto do alvo mesmo com o jogo seguindo os 60 Hz da tela.
        cps *= static_cast<float>(audio->rateCorrection());
        ap.cpsFx = static_cast<int32_t>(cps * 65536.0f);
        ap.invS1 = 131072.0f / sr;
        ap.invS2 = 65536.0f / sr;
        ap.invS3 = 524288.0f / sr;
    }
    return ap;
}

int GbCore::runSlice(int targetCycles, bool skipRender, AudioEngine* audio, const AudioFrameParams& ap) {
    curSkip_ = skipRender;
    curAudio_ = audio;
    curAp_ = ap;
    budget_ = calcBudget();
    int n = 0;
    while (n < targetCycles) {
        if (halted_ && !(ie_ & if_ & 31)) {
            flushPending();
            int rem = (targetCycles - n) << dbl_;
            int toScanline = (dot_ < 252 && ((io_[0x41] & 8) || hon_)) ? (252 - dot_) : (456 - dot_);
            if (toScanline <= 0) toScanline = 4;
            int toEvent = toScanline << dbl_;
            if (toEvent > rem) toEvent = rem;
            if (io_[7] & 4) {
                int per = kTimerPeriods[io_[7] & 3];
                int toTimer = per - (div_ & (per - 1));
                if (toTimer <= 0) toTimer = 4;
                if (toTimer < toEvent) toEvent = toTimer;
            }
            if (ap.active) {
                int toAudio = ((ap.cpsFx - ak_) >> 16) << dbl_;
                if (toAudio >= 4 && toAudio < toEvent) toEvent = toAudio;
            }
            int c = toEvent & ~3;
            if (c < 4) c = 4;
            adv(c, c);
            n += (c >> dbl_);
            budget_ = calcBudget();
            continue;
        }
        const int c = __builtin_expect(hdmaStall_ == 0, 1) ? step() : takeHdmaStall();
        pend_ += c;
        pendT_ += c - tSync_;
        tSync_ = 0;
        n += (c >> dbl_);
        if (pend_ >= budget_) flushPending();
    }
    flushPending();
    return n;
}

void GbCore::runFrame(bool skipRender, AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQuality) {
    if ((++rtcTickSkip_ & 63) == 0) tickRtc();
    pollColorMode();
    if (__builtin_expect(!cheats_.empty(), 0)) applySharkCheats();
    AudioFrameParams ap = buildAudioParams(audio, mute, vol, ffMul, lowAudioQuality);
    uint8_t ld, lb;
    beginInputFrame(ld, lb);
    runSlice(70224, skipRender, audio, ap);
    endInputFrame(ld, lb);
    if (!skipRender) frameDirty_ = true;
}

void GbCore::runLinkFrame(
    GbCore& p1, GbCore& p2, int activePlayer,
    bool skipRender, AudioEngine* audio, bool mute, float vol, int ffMul, bool lowAudioQuality) {
    if ((++p1.rtcTickSkip_ & 63) == 0) p1.tickRtc();
    if ((++p2.rtcTickSkip_ & 63) == 0) p2.tickRtc();
    p1.pollColorMode();
    p2.pollColorMode();
    if (__builtin_expect(!p1.cheats_.empty(), 0)) p1.applySharkCheats();
    if (__builtin_expect(!p2.cheats_.empty(), 0)) p2.applySharkCheats();
    AudioFrameParams apActive = p1.buildAudioParams(audio, mute, vol, ffMul, lowAudioQuality);
    AudioFrameParams apSilent;
    uint8_t l1d, l1b, l2d, l2b;
    p1.beginInputFrame(l1d, l1b);
    p2.beginInputFrame(l2d, l2b);
    int n1 = 0, n2 = 0;
    while (n1 < 70224 || n2 < 70224) {
        if (n1 < 70224) {
            int slice = std::min(456, 70224 - n1);
            n1 += p1.runSlice(slice, skipRender && activePlayer == 0, audio, activePlayer == 0 ? apActive : apSilent);
        }
        if (n2 < 70224) {
            int slice = std::min(456, 70224 - n2);
            n2 += p2.runSlice(slice, skipRender && activePlayer == 1, audio, activePlayer == 1 ? apActive : apSilent);
        }
    }
    p1.endInputFrame(l1d, l1b);
    p2.endInputFrame(l2d, l2b);
    if (!skipRender) {
        p1.frameDirty_ = true;
        p2.frameDirty_ = true;
    }
}

std::vector<uint8_t> GbCore::saveState() const {
    std::vector<uint8_t> out;
    saveStateInto(out);
    return out;
}

void GbCore::saveStateInto(std::vector<uint8_t>& out) const {
    out.clear();   // reaproveita a memória já reservada (rewind não aloca durante o jogo)
    auto pushVal = [&](const void* p, size_t sz) {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + sz);
    };
    const uint32_t magic = 0x414D5331; // AMS1
    pushVal(&magic, sizeof(magic));
    pushVal(r_, sizeof(r_));
    pushVal(&z_, 1); pushVal(&n_, 1); pushVal(&h_, 1); pushVal(&c_, 1);
    pushVal(&sp_, 2); pushVal(&pc_, 2); pushVal(&ime_, 1); pushVal(&eiP_, 1);
    uint8_t hl = halted_ ? 1 : 0, cg = cgb_ ? 1 : 0, hn = hon_ ? 1 : 0, rn = ren_ ? 1 : 0;
    pushVal(&hl, 1); pushVal(&ie_, 1); pushVal(&if_, 1); pushVal(&div_, 2);
    pushVal(&tacc_, 4); pushVal(&dot_, 4); pushVal(&ly_, 4);
    pushVal(&bank_, 4); pushVal(&rab_, 4); pushVal(&rn, 1);
    pushVal(&b1_, 4); pushVal(&b2_, 4); pushVal(&mode_, 4);
    pushVal(&cg, 1); pushVal(&vbk_, 4); pushVal(&sb_, 4);
    pushVal(&dbl_, 4); pushVal(&spd_, 4); pushVal(&hn, 1);
    pushVal(&hrem_, 4); pushVal(&hs_, 2); pushVal(&hd_, 2);
    pushVal(&bcps_, 1); pushVal(&ocps_, 1);
    pushVal(&apu_, sizeof(apu_));
    pushVal(vram_, sizeof(vram_));
    pushVal(wram_, sizeof(wram_));
    pushVal(oam_, sizeof(oam_));
    pushVal(hram_, sizeof(hram_));
    pushVal(eram_, sizeof(eram_));
    pushVal(io_, sizeof(io_));
    pushVal(bcp_, sizeof(bcp_));
    pushVal(ocp_, sizeof(ocp_));
    pushVal(&wly_, 4); // campo novo no fim: estados antigos continuam abrindo
}

bool GbCore::loadState(const uint8_t* data, size_t size) {
    if (!data || size < 16) return false;
    size_t pos = 0;
    auto popVal = [&](void* p, size_t sz) -> bool {
        if (pos + sz > size) return false;
        std::memcpy(p, data + pos, sz);
        pos += sz;
        return true;
    };
    // Confere o tamanho antes de tocar em qualquer coisa: um arquivo cortado não pode deixar o jogo
    // meio carregado (CPU de um estado, memória de outro).
    constexpr size_t kFixed = 4 + 8 + 4 + 2 + 2 + 1 + 1 + 1 + 1 + 1 + 2 + 4 + 4 + 4 + 4 + 4 + 1 + 4 + 4 + 4 +
                              1 + 4 + 4 + 4 + 4 + 1 + 4 + 2 + 2 + 1 + 1;
    const size_t required = kFixed + sizeof(apu_) + sizeof(vram_) + sizeof(wram_) + sizeof(oam_) + sizeof(hram_) +
                            sizeof(eram_) + sizeof(io_) + sizeof(bcp_) + sizeof(ocp_);
    if (size < required) return false;
    uint32_t magic = 0;
    if (!popVal(&magic, sizeof(magic)) || magic != 0x414D5331) return false;
    {
        // Estado de GBC num jogo de GB (ou o contrário) não é compatível.
        uint8_t cgFlag = 0;
        std::memcpy(&cgFlag, data + 4 + 8 + 4 + 2 + 2 + 1 + 1 + 1 + 1 + 1 + 2 + 4 + 4 + 4 + 4 + 4 + 1 + 4 + 4 + 4, 1);
        if ((cgFlag != 0) != cgb_) return false;
    }
    uint8_t hl = 0, cg = 0, hn = 0, rn = 0;
    if (!popVal(r_, sizeof(r_)) || !popVal(&z_, 1) || !popVal(&n_, 1) || !popVal(&h_, 1) || !popVal(&c_, 1) ||
        !popVal(&sp_, 2) || !popVal(&pc_, 2) || !popVal(&ime_, 1) || !popVal(&eiP_, 1) ||
        !popVal(&hl, 1) || !popVal(&ie_, 1) || !popVal(&if_, 1) || !popVal(&div_, 2) ||
        !popVal(&tacc_, 4) || !popVal(&dot_, 4) || !popVal(&ly_, 4) ||
        !popVal(&bank_, 4) || !popVal(&rab_, 4) || !popVal(&rn, 1) ||
        !popVal(&b1_, 4) || !popVal(&b2_, 4) || !popVal(&mode_, 4) ||
        !popVal(&cg, 1) || !popVal(&vbk_, 4) || !popVal(&sb_, 4) ||
        !popVal(&dbl_, 4) || !popVal(&spd_, 4) || !popVal(&hn, 1) ||
        !popVal(&hrem_, 4) || !popVal(&hs_, 2) || !popVal(&hd_, 2) ||
        !popVal(&bcps_, 1) || !popVal(&ocps_, 1) ||
        !popVal(&apu_, sizeof(apu_)) ||
        !popVal(vram_, sizeof(vram_)) || !popVal(wram_, sizeof(wram_)) ||
        !popVal(oam_, sizeof(oam_)) || !popVal(hram_, sizeof(hram_)) ||
        !popVal(eram_, sizeof(eram_)) || !popVal(io_, sizeof(io_)) ||
        !popVal(bcp_, sizeof(bcp_)) || !popVal(ocp_, sizeof(ocp_))) {
        return false;
    }
    if (!popVal(&wly_, 4)) wly_ = 0;
    pend_ = 0; pendT_ = 0; budget_ = 0; tSync_ = 0; hdmaStall_ = 0;
    halted_ = hl != 0; cgb_ = cg != 0; hon_ = hn != 0; ren_ = rn != 0;
    huc1Ir_ = false;
    bank0Off_ = (mbc_ == 1 && mode_) ? (static_cast<size_t>(b2_ << 5) * 0x4000) & romMask_ : 0;
    setBank(bank_);
    vbkOff_ = static_cast<size_t>(vbk_) << 13;
    rabOff_ = ramBankOff(rab_);
    sbOff_ = static_cast<size_t>(sb_) << 12;
    syncPal();
    updatePages();
    frameDirty_ = true;
    return true;
}
