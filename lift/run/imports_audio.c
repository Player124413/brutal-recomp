/* Sound: FMOD (lifted, see modules.c) opens libasound.so.2 with dlopen and plays through
   its snd_pcm_* functions. They are implemented here, on top of an audio sink:
     AUDIO=file.wav   writes the mix to a file, paced like a real device (for tests)
     otherwise        the host device (SDL, linux/window.c), else silence paced in real time
   Nothing else of ALSA exists: one playback device with interleaved samples. */
#define _GNU_SOURCE
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "runtime.h"

__attribute__((weak)) int audio_device_open(unsigned rate, unsigned channels) { (void)rate; (void)channels; return -1; }
__attribute__((weak)) void audio_device_write(const s16 *samples, unsigned frames) { (void)samples; (void)frames; }

static struct {
    unsigned rate, channels, format; /* what the guest asked for */
    int opened, mode;                /* mode: 0 silence, 1 wav, 2 device */
    FILE *wav;
    u64 frames, started;
    unsigned buffer, period;
} out = {44100, 2, 2, 0, 0, 0, 0, 0, 0, 8192, 1024};

static void wav_header(void) {
    u32 data = (u32)(out.frames * out.channels * 2), h[11] = {0x46464952, 36 + data, 0x45564157, 0x20746d66, 16,
        1 | out.channels << 16, out.rate, out.rate * out.channels * 2, out.channels * 2 | 16 << 16, 0x61746164, data};
    fseek(out.wav, 0, SEEK_SET);
    fwrite(h, 4, 11, out.wav);
    fseek(out.wav, 0, SEEK_END);
    fflush(out.wav);
}

int audio_start(unsigned rate, unsigned channels) {
    out.rate = rate; out.channels = channels; out.frames = 0; out.started = time_ns();
    const char *file = getenv("AUDIO");
    if (file && *file) {
        out.wav = fopen(file, "wb");
        if (!out.wav) return -1;
        out.mode = 1;
        wav_header();
    } else out.mode = audio_device_open(rate, channels) ? 0 : 2;
    fprintf(stderr, "audio: %u Hz, %u channels, %s\n", rate, channels,
            out.mode == 1 ? "to the file" : out.mode == 2 ? "device" : "silence");
    return 0;
}

__attribute__((weak)) void platform_report(void) {}
/* STATS: is there sound at all (peak), does it keep up with the clock, and how long does the mixer wait here */
static struct { u64 frames, waited, last; int peak; unsigned writes; } told;
void audio_report(void) {
    if (!told.writes && !told.last) return;
    u64 now = time_ns();
    if (told.last)
        fprintf(stderr, "audio: %.0f %% of real time written in %u writes, peak %d of 32767, %.0f %% of the time waiting for the device\n",
                told.frames * 1e11 / out.rate / (double)(now - told.last), told.writes, told.peak,
                told.waited * 100.0 / (double)(now - told.last));
    told.frames = told.waited = 0; told.peak = 0; told.writes = 0; told.last = now;
}
/* blocks until the device (or the clock) can take the frames */
void audio_write(const s16 *samples, unsigned frames) {
    for (unsigned i = 0; i < frames * out.channels; i++) {
        int v = samples[i] < 0 ? -samples[i] : samples[i];
        if (v > told.peak) told.peak = v;
    }
    told.frames += frames; told.writes++;
    u64 t0 = time_ns();
    if (out.mode == 2) { audio_device_write(samples, frames); told.waited += time_ns() - t0; }
    else {
        if (out.mode == 1) fwrite(samples, 2 * out.channels, frames, out.wav);
        u64 due = out.started + (out.frames + frames) * 1000000000ull / out.rate, now = time_ns();
        if (due > now + 100000000ull) usleep((due - now - 100000000ull) / 1000); /* 100 ms ahead of the clock */
    }
    u64 before = out.frames;
    out.frames += frames;
    if (out.mode == 1 && before / out.rate != out.frames / out.rate) wav_header();
}

/* ---- dlopen: only libasound.so.2 exists ---- */
#define ALSA_HANDLE 0xa15a0001u
IMP(dlopen) {
    const char *name = A(0) ? S(0) : "";
    int supported = !strncmp(name, "libasound.so", 12);
    if (!supported) fprintf(stderr, "dlopen: unavailable library %s (requested from %08x)\n",
                            name, rd32(c->sp.e));
    RET(supported ? ALSA_HANDLE : 0);
}
IMP(dlsym) {
    const char *name = S(1);
    Import fn = A(0) == ALSA_HANDLE && !strncmp(name, "snd_", 4) ? find_import(name) : 0;
    if (!fn) fprintf(stderr, "dlsym: unresolved %s (handle %08x, requested from %08x)\n",
                     name, A(0), rd32(c->sp.e));
    RET(fn ? fake_function(name, fn) : 0);
}
IMP(dlclose) { RET(0); }
IMP(system) { RET(256); } /* "pulseaudio --check": not running */

/* ---- ALSA ---- */
/* hw params, as laid out here: format, channels, rate, buffer frames, period frames */
enum { P_FORMAT, P_CHANNELS, P_RATE, P_BUFFER, P_PERIOD, P_WORDS = 8 };
IMP(snd_pcm_open) {
    if (A(2) != 0) { RET(-19 /* ENODEV: no recording */); return; }
    static u32 pcm;
    if (!pcm) pcm = heap_alloc(16, 16);
    wr32(A(0), pcm);
    RET(0);
}
IMP(snd_pcm_close) { RET(0); }
IMP(snd_pcm_hw_params_sizeof) { RET(P_WORDS * 4); }
IMP(snd_pcm_hw_params_any) { memset(P(1), 0, P_WORDS * 4); wr32(A(1) + 4 * P_CHANNELS, 2); wr32(A(1) + 4 * P_RATE, 44100); RET(0); }
IMP(snd_pcm_hw_params_set_access) { RET(0); }
IMP(snd_pcm_hw_params_set_format) { wr32(A(1) + 4 * P_FORMAT, A(2)); RET(0); }
IMP(snd_pcm_hw_params_set_channels) { wr32(A(1) + 4 * P_CHANNELS, A(2)); RET(0); }
IMP(snd_pcm_hw_params_set_rate) { wr32(A(1) + 4 * P_RATE, A(2)); RET(0); }
IMP(snd_pcm_hw_params_set_buffer_size_near) { wr32(A(1) + 4 * P_BUFFER, rd32(A(2))); RET(0); }
IMP(snd_pcm_hw_params_set_period_size_near) { wr32(A(1) + 4 * P_PERIOD, rd32(A(2))); RET(0); }
IMP(snd_pcm_hw_params) {
    out.format = rd32(A(1) + 4 * P_FORMAT);
    out.buffer = rd32(A(1) + 4 * P_BUFFER);
    out.period = rd32(A(1) + 4 * P_PERIOD);
    RET(audio_start(rd32(A(1) + 4 * P_RATE), rd32(A(1) + 4 * P_CHANNELS)) ? -5 : 0);
}
IMP(snd_pcm_nonblock) { RET(0); }
IMP(snd_pcm_prepare) { RET(0); }
IMP(snd_pcm_readi) { RET(-22); }
IMP(snd_pcm_writei) {
    unsigned frames = A(2), channels = out.channels;
    static s16 *buf;
    static unsigned room;
    if (frames > room) { free(buf); buf = malloc(room = frames * channels * 2 + 64); }
    const u8 *src = P(1);
    for (unsigned i = 0; i < frames * channels; i++) {
        switch (out.format) {
        case 2: buf[i] = ((const s16 *)src)[i]; break;                                  /* S16_LE */
        case 6: case 10: buf[i] = (s16)(((const s32 *)src)[i] >> (out.format == 6 ? 8 : 16)); break; /* S24_LE, S32_LE */
        case 14: {                                                                        /* FLOAT_LE */
            float f = ((const float *)src)[i] * 32767.0f;
            buf[i] = f > 32767 ? 32767 : f < -32768 ? -32768 : (s16)f;
            break;
        }
        default: buf[i] = 0;
        }
    }
    audio_write(buf, frames);
    RET(frames);
}
IMP(snd_strerror) { static u32 s; if (!s) { s = heap_alloc(32, 4); strcpy((char *)host_ptr(s), "audio error"); } RET(s); }
IMP(snd_device_name_hint) {
    u32 list = heap_alloc(16, 16);
    wr32(list, list + 8); wr32(list + 4, 0); wr32(list + 8, 1); /* one hint, an opaque number */
    wr32(A(2), list);
    RET(0);
}
IMP(snd_device_name_get_hint) {
    const char *id = S(1), *value = !strcmp(id, "NAME") ? "default" : !strcmp(id, "DESC") ? "Default audio" : 0;
    if (!value) { RET(0); return; }
    u32 p = heap_alloc(strlen(value) + 1, 4);
    strcpy((char *)host_ptr(p), value);
    RET(p);
}
IMP(snd_device_name_free_hint) { RET(0); }
