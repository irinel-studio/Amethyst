#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

class TripleVideoBuffer {
public:
    static constexpr int kMaxW = 256;   // SNES: 256x224
    static constexpr int kMaxH = 224;
    static constexpr int kMaxPixels = kMaxW * kMaxH;

    uint32_t* writeBuffer() {
        return buffers_[writeIdx_].data();
    }

    void publishWrite(int w, int h) {
        size_[writeIdx_] = {w, h};
        uint8_t prevReady = readyIdx_.exchange(writeIdx_, std::memory_order_acq_rel);
        writeIdx_ = prevReady;
        hasNewFrame_.store(true, std::memory_order_release);
        emulatedFrames_.fetch_add(1, std::memory_order_relaxed);
    }

    const uint32_t* acquireReadIfUpdated(int& outW, int& outH) {
        if (!hasNewFrame_.exchange(false, std::memory_order_acq_rel)) {
            outW = lastW_;
            outH = lastH_;
            return nullptr;
        }
        readIdx_ = readyIdx_.exchange(readIdx_, std::memory_order_acq_rel);
        lastW_ = size_[readIdx_].w;
        lastH_ = size_[readIdx_].h;
        outW = lastW_;
        outH = lastH_;
        return buffers_[readIdx_].data();
    }

    int consumeFrameDelta() {
        return static_cast<int>(emulatedFrames_.exchange(0, std::memory_order_relaxed));
    }

    void requestRedraw() {
        hasNewFrame_.store(true, std::memory_order_release);
    }

    void resetSize(int w, int h) {
        lastW_ = w;
        lastH_ = h;
        for (auto& b : buffers_) b.fill(0xFF000000u);
        for (auto& s : size_) s = {w, h};
        hasNewFrame_.store(true, std::memory_order_release);
    }

private:
    struct Dim { int w = 160; int h = 144; };
    std::array<std::array<uint32_t, kMaxPixels>, 3> buffers_{};
    std::array<Dim, 3> size_{};
    uint8_t writeIdx_ = 0;
    uint8_t readIdx_ = 1;
    std::atomic<uint8_t> readyIdx_{2};
    std::atomic<bool> hasNewFrame_{false};
    std::atomic<uint32_t> emulatedFrames_{0};
    int lastW_ = 160;
    int lastH_ = 144;
};
