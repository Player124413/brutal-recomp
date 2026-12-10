/* A stand-in for the NDK's <aaudio/AAudio.h>, for the host syntax check. */
#ifndef AAUDIO_H_STUB
#define AAUDIO_H_STUB
#include <stdint.h>
typedef struct AAudioStream AAudioStream;
typedef struct AAudioStreamBuilder AAudioStreamBuilder;
typedef int32_t aaudio_result_t;
typedef int32_t aaudio_direction_t;
typedef int32_t aaudio_format_t;
typedef int32_t aaudio_performance_mode_t;
typedef int32_t aaudio_sharing_mode_t;
enum { AAUDIO_OK = 0, AAUDIO_ERROR_DISCONNECTED = -899, AAUDIO_ERROR_INVALID_STATE = -895,
       AAUDIO_ERROR_TIMEOUT = -898 };
enum { AAUDIO_DIRECTION_OUTPUT = 1 };
enum { AAUDIO_FORMAT_PCM_I16 = 1 };
enum { AAUDIO_PERFORMANCE_MODE_NONE = 10 };
enum { AAUDIO_SHARING_MODE_SHARED = 1 };
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder **builder);
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, aaudio_direction_t d);
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, aaudio_format_t f);
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t rate);
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t channels);
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, aaudio_performance_mode_t m);
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, aaudio_sharing_mode_t m);
void AAudioStreamBuilder_setBufferCapacityInFrames(AAudioStreamBuilder *b, int32_t frames);
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **stream);
void AAudioStreamBuilder_delete(AAudioStreamBuilder *b);
aaudio_result_t AAudioStream_requestStart(AAudioStream *s);
aaudio_result_t AAudioStream_requestStop(AAudioStream *s);
aaudio_result_t AAudioStream_close(AAudioStream *s);
aaudio_result_t AAudioStream_write(AAudioStream *s, const void *buffer, int32_t numFrames, int64_t timeout);
int32_t AAudioStream_getSampleRate(AAudioStream *s);
int32_t AAudioStream_getChannelCount(AAudioStream *s);
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream *s);
int32_t AAudioStream_getFramesPerBurst(AAudioStream *s);
int64_t AAudioStream_getXRunCount(AAudioStream *s);
const char *AAudio_convertResultToText(aaudio_result_t r);
#endif
