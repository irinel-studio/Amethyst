// Stub mínimo do AAudio para compilar o benchmark no PC (Linux/Windows). Nunca toca som.
#pragma once
#include <cstdint>
typedef int32_t aaudio_result_t;
typedef int32_t aaudio_data_callback_result_t;
typedef struct AAudioStreamStruct AAudioStream;
typedef struct AAudioStreamBuilderStruct AAudioStreamBuilder;
typedef aaudio_data_callback_result_t (*AAudioStream_dataCallback)(AAudioStream*, void*, void*, int32_t);
enum { AAUDIO_OK = 0, AAUDIO_ERROR = -1, AAUDIO_DIRECTION_OUTPUT = 0, AAUDIO_FORMAT_PCM_FLOAT = 2,
       AAUDIO_PERFORMANCE_MODE_NONE = 10, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY = 12,
       AAUDIO_SHARING_MODE_SHARED = 1, AAUDIO_CALLBACK_RESULT_CONTINUE = 0 };
inline aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** b) { *b = nullptr; return AAUDIO_ERROR; }
inline void AAudioStreamBuilder_setDirection(AAudioStreamBuilder*, int) {}
inline void AAudioStreamBuilder_setFormat(AAudioStreamBuilder*, int) {}
inline void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder*, int) {}
inline void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, int) {}
inline void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, int) {}
inline void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder*, AAudioStream_dataCallback, void*) {}
inline aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder*, AAudioStream** s) { *s = nullptr; return AAUDIO_ERROR; }
inline void AAudioStreamBuilder_delete(AAudioStreamBuilder*) {}
inline int32_t AAudioStream_getSampleRate(AAudioStream*) { return 48000; }
inline int32_t AAudioStream_getFramesPerBurst(AAudioStream*) { return 192; }
inline aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream*, int32_t) { return 0; }
inline aaudio_result_t AAudioStream_requestStart(AAudioStream*) { return 0; }
inline aaudio_result_t AAudioStream_requestStop(AAudioStream*) { return 0; }
inline aaudio_result_t AAudioStream_close(AAudioStream*) { return 0; }
