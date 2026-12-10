/* The sound device under the ALSA emulation (imports_audio.c): AAudio, since
   Android 8.1. FMOD (lifted, see modules.c) mixes 16 bit stereo into the ring the
   ALSA calls write to; this file plays it.

   AAudio asks for the lowest latency the device has; the game mixes in chunks of
   about 20 ms (FMOD's own buffer), so the stream is opened with a buffer of two
   bursts and writes block until there is room. Under a slow frame the ring is the
   slack: 8 buffers of 1024 frames are queued before a write waits, about 180 ms at
   44.1 kHz, the same figure linux/window.c uses. */
#define _GNU_SOURCE
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <aaudio/AAudio.h>
#include <android/log.h>
#include "runtime.h"

#define TAG "brutal-audio"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

static AAudioStream *stream;
static unsigned rate_, channels_;
static unsigned long long written;
static int failed;

static void close_stream(void) {
    if (!stream) return;
    AAudioStream_requestStop(stream);
    AAudioStream_close(stream);
    stream = 0;
}

int audio_device_open(unsigned rate, unsigned channels) {
    close_stream();
    failed = 0;
    rate_ = rate;
    channels_ = channels;
    AAudioStreamBuilder *builder = 0;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) {
        LOGE("no AAudio builder");
        failed = 1;
        return -1;
    }
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setSampleRate(builder, (int32_t)rate);
    AAudioStreamBuilder_setChannelCount(builder, (int32_t)channels);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_NONE);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    /* two bursts: enough to ride out a compositor hiccup, short enough for the
       picture and the sound to stay in step */
    AAudioStreamBuilder_setBufferCapacityInFrames(builder, 4096);
    aaudio_result_t r = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (r != AAUDIO_OK || !stream) {
        LOGE("AAudio open failed: %s", AAudio_convertResultToText(r));
        stream = 0;
        failed = 1;
        return -1;
    }
    if (AAudioStream_getSampleRate(stream) != (int32_t)rate || AAudioStream_getChannelCount(stream) != (int32_t)channels)
        LOGI("device rate %d channels %d (asked %u/%u)", AAudioStream_getSampleRate(stream),
             AAudioStream_getChannelCount(stream), rate, channels);
    r = AAudioStream_requestStart(stream);
    if (r != AAUDIO_OK) {
        LOGE("AAudio start failed: %s", AAudio_convertResultToText(r));
        close_stream();
        failed = 1;
        return -1;
    }
    LOGI("AAudio: %d Hz, %d channels, buffer %d frames, %d per burst", AAudioStream_getSampleRate(stream),
         AAudioStream_getChannelCount(stream), AAudioStream_getBufferSizeInFrames(stream),
         AAudioStream_getFramesPerBurst(stream));
    return 0;
}

void audio_device_write(const s16 *samples, unsigned frames) {
    if (!stream || failed) { /* no device: the caller paces itself, as with silence */
        static unsigned long long last;
        (void)last;
        usleep((useconds_t)(frames * 1000000ull / (rate_ ? rate_ : 44100)));
        return;
    }
    const uint8_t *p = (const uint8_t *)samples;
    unsigned bytes_per_frame = channels_ * 2;
    unsigned left = frames;
    while (left) {
        int32_t n = AAudioStream_write(stream, p, (int32_t)left, 20000000 /* 20 ms */);
        if (n < 0) {
            if (n == AAUDIO_ERROR_DISCONNECTED || n == AAUDIO_ERROR_INVALID_STATE) {
                LOGE("AAudio stream lost (%s): silence from here on", AAudio_convertResultToText(n));
                failed = 1;
                close_stream();
                return;
            }
            if (n == AAUDIO_ERROR_TIMEOUT) continue;
            LOGE("AAudio write: %s", AAudio_convertResultToText(n));
            return;
        }
        p += (size_t)n * bytes_per_frame;
        left -= (unsigned)n;
        written += (unsigned long long)n;
    }
}

void android_audio_stop(void) { close_stream(); }

/* the ten second report (called from platform.c, next to the CPU figures) */
void android_audio_stats(void) {
    if (!stream) return;
    int64_t under = AAudioStream_getXRunCount(stream);
    LOGI("audio: %llu frames written, %lld underruns", written, (long long)under);
}
