#include "audio_engine.hpp"
#include <algorithm>

#if defined(__ANDROID__)
namespace {
aaudio_data_callback_result_t audioCb(
    AAudioStream*, void* userData, void* audioData, int32_t numFrames) {
    return static_cast<AudioEngine*>(userData)->onAudioReady(static_cast<float*>(audioData), numFrames);
}
} // namespace
#endif

AudioEngine::~AudioEngine() {
    stop();
}

#if defined(__ANDROID__)
bool AudioEngine::start(int bufferMode) {
    stop();
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) return false;
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    // MediaTek HALs costumam estalar no caminho MMAP LOW_LATENCY; usar NONE em Normal/Safe
    AAudioStreamBuilder_setPerformanceMode(builder,
        (bufferMode == 0) ? AAUDIO_PERFORMANCE_MODE_LOW_LATENCY : AAUDIO_PERFORMANCE_MODE_NONE);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setDataCallback(builder, audioCb, this);

    aaudio_result_t res = AAudioStreamBuilder_openStream(builder, &stream_);
    AAudioStreamBuilder_delete(builder);
    if (res != AAUDIO_OK || !stream_) {
        stream_ = nullptr;
        return false;
    }

    sampleRate_ = AAudioStream_getSampleRate(stream_);
    int32_t burst = AAudioStream_getFramesPerBurst(stream_);
    int mult = (bufferMode == 0) ? 3 : (bufferMode == 2) ? 8 : 5;
    prebufferFrames_ = (bufferMode == 0) ? 1024u : (bufferMode == 2) ? 2400u : 1600u;
    if (burst > 0) {
        AAudioStream_setBufferSizeInFrames(stream_, std::max(burst * mult, 1536));
    }
    clear();
    if (AAudioStream_requestStart(stream_) != AAUDIO_OK) {
        stop();
        return false;
    }
    active_.store(true, std::memory_order_relaxed);
    return true;
}

void AudioEngine::stop() {
    active_.store(false, std::memory_order_relaxed);
    if (stream_) {
        AAudioStream_requestStop(stream_);
        AAudioStream_close(stream_);
        stream_ = nullptr;
    }
}
#else
bool AudioEngine::start(int bufferMode) {
    stop();
    prebufferFrames_ = (bufferMode == 0) ? 1024u : (bufferMode == 2) ? 2400u : 1600u;
    clear();
    active_.store(true, std::memory_order_relaxed);
    return true;
}

void AudioEngine::stop() {
    active_.store(false, std::memory_order_relaxed);
}
#endif

void AudioEngine::setPaused(bool paused) {
    paused_.store(paused, std::memory_order_relaxed);
    if (paused) clear();
}

void AudioEngine::clear() {
    readIdx_.store(writeIdx_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    avEma_ = -1.0;
    lastL_ = 0.0f;
    lastR_ = 0.0f;
    primed_ = false;
}

int AudioEngine::available() const {
    uint32_t w = writeIdx_.load(std::memory_order_acquire);
    uint32_t r = readIdx_.load(std::memory_order_acquire);
    return static_cast<int>((w - r) & kBufMask);
}

double AudioEngine::rateCorrection() {
    if (!isActive()) { avEma_ = -1.0; return 1.0; }
    const double target = static_cast<double>(prebufferFrames_) + sampleRate_ / 120.0;
    const double av = static_cast<double>(available());
    // A placa de som tira amostras em blocos (10–40 ms): a média evita que a correção pule a cada quadro.
    avEma_ = (avEma_ < 0.0) ? av : avEma_ + (av - avEma_) * 0.08;
    double dev = (avEma_ - target) / target;
    if (dev > 1.0) dev = 1.0; else if (dev < -1.0) dev = -1.0;
    // ±1%: cobre a diferença entre os 59,73 quadros/s do Game Boy e os 60 Hz da tela (0,46%)
    // com folga, e continua inaudível (menos de 1/5 de semitom).
    return 1.0 + 0.01 * dev;
}

void AudioEngine::pushSample(float l, float r) {
    if (recOn_.load(std::memory_order_relaxed)) {
        const uint32_t rw = recW_.load(std::memory_order_relaxed);
        const uint32_t rr = recR_.load(std::memory_order_acquire);
        if (rw - rr < static_cast<uint32_t>(kRecSize - 1)) {
            auto toS16 = [](float v) -> int16_t {
                v = v < -1.0f ? -1.0f : (v > 1.0f ? 1.0f : v);
                return static_cast<int16_t>(v * 32767.0f);
            };
            recBuf_[(rw & kRecMask) * 2] = toS16(l);
            recBuf_[(rw & kRecMask) * 2 + 1] = toS16(r);
            recW_.store(rw + 1, std::memory_order_release);
        }
    }
    uint32_t w = writeIdx_.load(std::memory_order_relaxed);
    uint32_t rd = readIdx_.load(std::memory_order_acquire);
    if (((w - rd) & kBufMask) >= static_cast<uint32_t>(kBufSize - 4)) return;
    bufL_[w & kBufMask] = l;
    bufR_[w & kBufMask] = r;
    writeIdx_.store(w + 1, std::memory_order_release);
}

void AudioEngine::render(float* out, int32_t numFrames) {
    if (paused_.load(std::memory_order_relaxed)) {
        if (gain_ < 0.0005f) {
            std::fill(out, out + numFrames * 2, 0.0f);
            lastL_ = 0.0f;
            lastR_ = 0.0f;
            lpL_ = 0.0f;
            lpR_ = 0.0f;
            gain_ = 0.0f;
            return;
        }
        for (int32_t i = 0; i < numFrames; ++i) {
            gain_ *= 0.985f;
            lpL_ *= 0.96f;
            lpR_ *= 0.96f;
            out[i * 2] = lpL_ * gain_;
            out[i * 2 + 1] = lpR_ * gain_;
        }
        return;
    }
    uint32_t w = writeIdx_.load(std::memory_order_acquire);
    uint32_t r = readIdx_.load(std::memory_order_relaxed);
    uint32_t av = (w - r) & kBufMask;
    if (!primed_) {
        if (av < prebufferFrames_) {
            if (gain_ < 0.0005f) {
                std::fill(out, out + numFrames * 2, 0.0f);
                lastL_ = 0.0f;
                lastR_ = 0.0f;
                lpL_ = 0.0f;
                lpR_ = 0.0f;
                gain_ = 0.0f;
            } else {
                for (int32_t i = 0; i < numFrames; ++i) {
                    gain_ *= 0.96f;
                    lpL_ *= 0.96f;
                    lpR_ *= 0.96f;
                    out[i * 2] = lpL_ * gain_;
                    out[i * 2 + 1] = lpR_ * gain_;
                }
            }
            return;
        }
        primed_ = true;
    }
    if (av > 6144) {
        r = w - prebufferFrames_ - 512u;
        av = prebufferFrames_ + 512u;
    }
    for (int32_t i = 0; i < numFrames; ++i) {
        if (av > 0) {
            lastL_ = bufL_[r & kBufMask];
            lastR_ = bufR_[r & kBufMask];
            ++r;
            --av;
        } else {
            lastL_ *= 0.96f;
            lastR_ *= 0.96f;
        }
        lpL_ += (lastL_ - lpL_) * 0.68f;
        lpR_ += (lastR_ - lpR_) * 0.68f;
        gain_ += (1.0f - gain_) * 0.015f;
        float outL = lpL_ * gain_;
        float outR = lpR_ * gain_;
        if (outL > 0.96f) outL = 0.96f; else if (outL < -0.96f) outL = -0.96f;
        if (outR > 0.96f) outR = 0.96f; else if (outR < -0.96f) outR = -0.96f;
        out[i * 2] = outL;
        out[i * 2 + 1] = outR;
    }
    readIdx_.store(r, std::memory_order_release);
}

#if defined(__ANDROID__)
aaudio_data_callback_result_t AudioEngine::onAudioReady(float* out, int32_t numFrames) {
    render(out, numFrames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
#endif

void AudioEngine::setRecording(bool on) {
    if (on) recR_.store(recW_.load(std::memory_order_acquire), std::memory_order_release);
    recOn_.store(on, std::memory_order_release);
}

int AudioEngine::readRecording(int16_t* out, int maxFrames) {
    const uint32_t w = recW_.load(std::memory_order_acquire);
    uint32_t r = recR_.load(std::memory_order_relaxed);
    int n = static_cast<int>(w - r);
    if (n > maxFrames) n = maxFrames;
    for (int i = 0; i < n; ++i, ++r) {
        out[i * 2] = recBuf_[(r & kRecMask) * 2];
        out[i * 2 + 1] = recBuf_[(r & kRecMask) * 2 + 1];
    }
    recR_.store(r, std::memory_order_release);
    return n;
}
