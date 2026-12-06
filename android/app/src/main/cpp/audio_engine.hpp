#pragma once
#include <aaudio/AAudio.h>
#include <atomic>
#include <cstdint>

class AudioEngine {
public:
    static constexpr int kBufSize = 8192;
    static constexpr int kBufMask = 8191;

    AudioEngine() = default;
    ~AudioEngine();

    bool start(int bufferMode); // 0=low, 1=normal, 2=safe
    void stop();
    void setPaused(bool paused);
    void clear();
    void pushSample(float l, float r);
    int sampleRate() const { return sampleRate_; }
    int available() const;
    int prebufferFrames() const { return static_cast<int>(prebufferFrames_); }
    bool isActive() const { return stream_ != nullptr && !paused_.load(std::memory_order_relaxed); }

    aaudio_data_callback_result_t onAudioReady(float* out, int32_t numFrames);

    // Cópia do som para o gravador de vídeo (um produtor: EmuThread; um consumidor: thread do gravador).
    void setRecording(bool on);
    int readRecording(int16_t* out, int maxFrames); // devolve quadros estéreo intercalados

private:
    AAudioStream* stream_ = nullptr;
    int sampleRate_ = 44100;
    float bufL_[kBufSize]{};
    float bufR_[kBufSize]{};
    std::atomic<uint32_t> writeIdx_{0};
    std::atomic<uint32_t> readIdx_{0};
    std::atomic<bool> paused_{false};
    float lastL_ = 0.0f;
    float lastR_ = 0.0f;
    float lpL_ = 0.0f;
    float lpR_ = 0.0f;
    float gain_ = 0.0f;
    bool primed_ = false;
    uint32_t prebufferFrames_ = 1536;

    static constexpr int kRecSize = 32768;
    static constexpr int kRecMask = kRecSize - 1;
    int16_t recBuf_[kRecSize * 2]{};
    std::atomic<bool> recOn_{false};
    std::atomic<uint32_t> recW_{0};
    std::atomic<uint32_t> recR_{0};
};
