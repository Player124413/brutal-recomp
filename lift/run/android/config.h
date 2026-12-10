/* What the launcher hands to the native side before the game starts, and the
   device facts the runtime works out for itself. */
#ifndef ANDROID_CONFIG_H
#define ANDROID_CONFIG_H
#include <stdint.h>

typedef struct {
    /* paths, all set by the JNI start call */
    char root[512];      /* the folder the game runs in (external files dir) */
    char bin[512];       /* .../Buddha.bin.x86 */
    char log[512];       /* stdout and stderr go here (also shown by the launcher) */
    char cache[512];     /* shader cache and settings the runtime writes */

    /* picture */
    char res[32];        /* "1280x720", "native", or "auto" */
    int display_w, display_h; /* the window in pixels */
    int refresh;         /* Hz of the display */

    /* the graphics settings of the launcher, as "NAME=VALUE;NAME=VALUE": everything
       that is a switch of gl4es or of the GL layer rather than a field above. Read
       by platform.c (env.c parses it); gl_env.txt in the game folder wins over it. */
    char switches[1024];

    /* behaviour */
    int gl_thread;       /* run the GL calls on their own thread (default 1) */
    int fps_overlay;     /* the frames per second on screen (default 0) */
    int vsync;           /* swap interval (default 1) */
    int stats;           /* the ten second report in the log (default 1) */
} AndroidConfig;

extern AndroidConfig android_config;

/* Device facts, worked out once (platform.c). */
int android_core_count(void);
int android_fastest_core(void);
long android_max_frequency(int core); /* kHz, 0 if unknown */
unsigned long long android_memory_mb(void);
const char *android_device_name(void); /* for the log and the launcher */
int android_device_tier(void);         /* 0 small, 1 middle, 2 fast */

#endif
