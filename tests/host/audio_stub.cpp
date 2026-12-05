// Implementação nula do AudioEngine para os testes no PC.
#include "audio_engine.hpp"
AudioEngine::~AudioEngine() {}
bool AudioEngine::start(int) { return false; }
void AudioEngine::stop() {}
void AudioEngine::setPaused(bool) {}
void AudioEngine::clear() {}
int AudioEngine::available() const { return 0; }
void AudioEngine::pushSample(float, float) {}
aaudio_data_callback_result_t AudioEngine::onAudioReady(float*, int32_t) { return 0; }
