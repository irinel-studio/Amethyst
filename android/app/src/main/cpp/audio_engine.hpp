#pragma once
#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#endif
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
    // Correção fina de ritmo (±1%) para o buffer ficar sempre perto do alvo. O relógio da placa de som
    // nunca bate exatamente com o relógio que cadencia os quadros; sem isso o buffer vai enchendo (e o
    // render() pula ~100 ms de som de uma vez: o som "acelera") ou esvaziando (silêncio curto: estalo).
    // > 1 = buffer cheio demais, gerar menos amostras; < 1 = buffer baixo, gerar mais.
    // Chamar só da EmuThread (guarda uma média do nível do buffer).
    double rateCorrection();
    bool isActive() const { return active_.load(std::memory_order_relaxed) && !paused_.load(std::memory_order_relaxed); }

    // Mistura numFrames quadros estéreo intercalados em out (usado pelo callback do sistema de som).
    void render(float* out, int32_t numFrames);
#if defined(__ANDROID__)
    aaudio_data_callback_result_t onAudioReady(float* out, int32_t numFrames);
#else
    // Versão de PC: quem toca o som é o lado Kotlin (Java Sound), que puxa as amostras com render().
    void setSampleRate(int rate) { sampleRate_ = rate; }
#endif

    // Cópia do som para o gravador de vídeo (um produtor: EmuThread; um consumidor: thread do gravador).
    void setRecording(bool on);
    int readRecording(int16_t* out, int maxFrames); // devolve quadros estéreo intercalados

private:
#if defined(__ANDROID__)
    AAudioStream* stream_ = nullptr;
#endif
    std::atomic<bool> active_{false};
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
    double avEma_ = -1.0; // média do nível do buffer (o som sai em blocos; sem média a correção oscila)

    static constexpr int kRecSize = 32768;
    static constexpr int kRecMask = kRecSize - 1;
    int16_t recBuf_[kRecSize * 2]{};
    std::atomic<bool> recOn_{false};
    std::atomic<uint32_t> recW_{0};
    std::atomic<uint32_t> recR_{0};
};
