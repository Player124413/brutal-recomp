/* SDL video, input and window: stubs for now. Handles are small guest allocations. */
#include <unistd.h>
#include <pthread.h>
#include "runtime.h"

#include "gl.h"
#ifdef ANDROID_GL
#include "android/gl/compat.h" /* gl_compat_report: what the GLES layer had to drop */
#endif
#define OK(name) IMP(name) { RET(0); }
#define HANDLE(name) IMP(name) { RET(heap_alloc(16, 16)); }

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
static u32 guest_string(const char *s) {
    u32 p = heap_alloc(strlen(s) + 1, 16);
    strcpy((char *)host_ptr(p), s);
    return p;
}
OK(SDL_Init) OK(SDL_InitSubSystem) OK(SDL_QuitSubSystem) OK(SDL_Quit) OK(SDL_DisableScreenSaver)
OK(SDL_GL_SetAttribute) OK(SDL_GL_SetSwapInterval)
IMP(SDL_GL_CreateContext) { RET(gl_create_context()); }
IMP(SDL_GL_MakeCurrent) { RET(gl_make_current(A(1))); } /* window, context */
/* STATS=1: every ten seconds the frames and draw calls since the last report */
#include <time.h>
unsigned long long gl_spent, swap_spent;
int gl_timing;
/* The last whole second's frames, for the Android overlay (jni.c). It is only an
   approximate figure, which is all a counter on the screen needs. */
volatile unsigned gl_fps;
unsigned long long time_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ull + t.tv_nsec;
}
void frame_stats(void) {
    static u32 frames, total;
    static time_t last;
    {   /* the one second counter, independent of the ten second report */
        static time_t fps_last;
        static unsigned fps_frames;
        time_t t = time(0);
        if (!fps_last) fps_last = t;
        fps_frames++;
        if (t != fps_last) { gl_fps = fps_frames; fps_frames = 0; fps_last = t; }
    }
    frames++; total++;
    time_t now = time(0);
    if (!last) last = now;
    if (getenv("STATS") && now - last >= 10) {
        static double used;
        struct timespec p;
#ifdef CLOCK_PROCESS_CPUTIME_ID
        clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &p);
#else
        p.tv_sec = p.tv_nsec = 0; /* no such clock: the figure reads 0 */
#endif
        double cpu = p.tv_sec + p.tv_nsec * 1e-9;
        fprintf(stderr, "stats: %u frames total, %u in %lds, %u draw calls, %.1f ms CPU per frame\n", total, frames,
                (long)(now - last), __atomic_exchange_n(&draw_calls, 0, __ATOMIC_RELAXED), (cpu - used) * 1000 / frames);
        used = cpu;
        {   /* wall time per frame: in the GL wrappers, in the swap, and everything else on the render thread */
            static unsigned long long gl0, swap0, t0;
            unsigned long long t = time_ns(), g = __atomic_load_n(&gl_spent, __ATOMIC_RELAXED), w = swap_spent;
            if (t0 && gl_timing)
                fprintf(stderr, "frame %.1f ms: GL calls %.1f, swap %.1f, game %.1f\n", (t - t0) * 1e-6 / frames,
                        (g - gl0) * 1e-6 / frames, (w - swap0) * 1e-6 / frames,
                        (t - t0 - (g - gl0) - (w - swap0)) * 1e-6 / frames);
            else if (t0) /* the time in GL is not measured without GLTIME=1 */
                fprintf(stderr, "frame %.1f ms: swap %.1f\n", (t - t0) * 1e-6 / frames, (w - swap0) * 1e-6 / frames);
            gl0 = g; swap0 = w; t0 = t;
        }
        fprintf(stderr, "memory: heap %u MB\n", heap_used() >> 20);
        if (current_cpu) { /* how often this thread's x87 registers had to be turned (cpu.h), which should be rare */
            static u32 turned;
            fprintf(stderr, "x87: %.1f rotations per frame\n", (double)(current_cpu->rotations - turned) / frames);
            turned = current_cpu->rotations;
        }
        platform_report();
        audio_report();
        wait_report(frames);
        gl_profile_report(frames);
#ifdef ANDROID_GL
        gl_compat_report(frames);
#endif
        fflush(stderr); fsync(fileno(stderr)); /* the log must reach the card even if the game is killed */
        frames = 0; last = now;
    }
}
IMP(SDL_GL_SwapWindow) { gl_swap(); frame_stats(); (void)c; }
OK(SDL_SetWindowDisplayMode) OK(SDL_SetWindowFullscreen) OK(SDL_SetWindowGrab) OK(SDL_SetWindowIcon)
OK(SDL_SetWindowPosition) OK(SDL_SetWindowSize) OK(SDL_SetRelativeMouseMode) OK(SDL_SetCursor)
OK(SDL_FreeSurface) OK(SDL_PushEvent) OK(SDL_GameControllerAddMapping)
OK(SDL_GetModState) OK(SDL_GetMouseState) OK(SDL_GetRelativeMouseState) OK(SDL_HasClipboardText)
HANDLE(SDL_CreateWindow) HANDLE(SDL_CreateRGBSurfaceFrom)
IMP(SDL_GetWindowID) { RET(1); }
/* RES=960x540: the game is told a smaller screen and draws fewer pixels; the window has that size and the
   console scales it up to the display */
void screen_size(int *w, int *h) {
    static int width, height;
    if (!width) {
        const char *s = getenv("RES");
        if (!s || sscanf(s, "%dx%d", &width, &height) != 2 || width < 320 || height < 180 || width > 1920 || height > 1080) {
            width = 1280; height = 720;
        }
        if (s) fprintf(stderr, "screen: %dx%d\n", width, height);
    }
    *w = width; *h = height;
}
IMP(SDL_GetWindowSize) { int w, h; screen_size(&w, &h); if (A(1)) wr32(A(1), w); if (A(2)) wr32(A(2), h); }
IMP(SDL_GetKeyboardState) { static u32 keys; if (!keys) { keys = heap_alloc(512, 16); memset(host_ptr(keys), 0, 512); } if (A(0)) wr32(A(0), 512); RET(keys); }
static void display_mode(u32 m) { /* SDL_DisplayMode: format, w, h, refresh, driverdata */
    int w, h;
    screen_size(&w, &h);
    wr32(m, 0x16161804); wr32(m + 4, w); wr32(m + 8, h); wr32(m + 12, 60); wr32(m + 16, 0);
}
IMP(SDL_GetNumDisplayModes) { RET(1); }
IMP(SDL_GetDisplayMode) { display_mode(A(2)); RET(0); }
IMP(SDL_GetDesktopDisplayMode) { display_mode(A(1)); RET(0); }
IMP(SDL_GetClosestDisplayMode) { display_mode(A(2)); RET(A(2)); }
IMP(SDL_ShowMessageBox) { /* flags, window, title, message */
    fprintf(stderr, "message box: %s: %s\n", (char *)host_ptr(rd32(A(0) + 8)), (char *)host_ptr(rd32(A(0) + 12)));
    if (A(1)) wr32(A(1), 0);
    RET(0);
}
IMP(SDL_GetClipboardText) { RET(guest_string("")); }

/* A scripted game controller, present if PRESS is set:
   PRESS="90:6,100:0" presses button 6 (start) 90 s after the start of the
   program and button 0 (A) after 100 s, each for half a second. Buttons are
   SDL_GameControllerButton numbers: 0 A, 1 B, 6 start, 11-14 d-pad.
   "300/40:0" repeats every 40 s from 300 s on. */
static double elapsed(void) {
    static struct timespec start;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (!start.tv_sec) start = now;
    return now.tv_sec - start.tv_sec + (now.tv_nsec - start.tv_nsec) * 1e-9;
}
__attribute__((constructor)) static void start_clock(void) { elapsed(); }
static struct { double at, every; int button; } script[128];
static int steps;
static void read_script(void) { /* once, but after the platform has set the environment */
    const char *p = getenv("PRESS");
    double at, every;
    int b, n;
    while (p && steps < 128) {
        if (sscanf(p, "%lf/%lf:%d%n", &at, &every, &b, &n) != 3 || every < 1) {
            if (sscanf(p, "%lf:%d%n", &at, &b, &n) != 2) break;
            every = 0;
        }
        script[steps].at = at; script[steps].every = every; script[steps++].button = b;
        p += n;
        if (*p == ',') p++;
    }
}
static int pressed(int button) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, read_script);
    if (!steps) return 0;
    double t = elapsed();
    for (int i = 0; i < steps; i++) {
        if (script[i].button != button || t < script[i].at) continue;
        double since = t - script[i].at, every = script[i].every;
        if (every) since -= every * (long)(since / every);
        if (since < 0.5) return 1;
    }
    return 0;
}
static int controller(void) { return getenv("PRESS") != 0; }
static u32 handle(void) {
    static u32 h;
    if (!h) h = heap_alloc(16, 16);
    return h;
}
IMP(SDL_PollEvent) {
    static int announced;
    if (controller() && A(0) && !announced) {
        announced = 1;
        memset(P(0), 0, 56);
        wr32(A(0), 0x653); /* SDL_CONTROLLERDEVICEADDED, which = 0 */
        RET(1);
        return;
    }
    RET(0);
}
IMP(SDL_NumJoysticks) { RET(controller()); }
IMP(SDL_IsGameController) { RET(controller()); }
IMP(SDL_GameControllerOpen) { fprintf(stderr, "controller opened\n"); RET(handle()); }
IMP(SDL_GameControllerClose) { RET(0); }
IMP(SDL_GameControllerGetAttached) { RET(1); }
IMP(SDL_GameControllerGetJoystick) { RET(handle()); }
IMP(SDL_GameControllerName) { static u32 s; if (!s) s = guest_string("Generic X-Box pad"); RET(s); }
IMP(SDL_GameControllerGetAxis) { RET(0); }
IMP(SDL_GameControllerGetButton) {
    static int last[32];
    int b = A(1) & 31, now = pressed(b);
    if (now && !last[b]) fprintf(stderr, "button %d pressed at %.0f s\n", b, elapsed());
    last[b] = now;
    RET(now);
}
IMP(SDL_JoystickOpen) { RET(handle()); }
IMP(SDL_JoystickClose) { RET(0); }
IMP(SDL_JoystickGetAttached) { RET(1); }
IMP(SDL_JoystickInstanceID) { RET(0); }
IMP(SDL_JoystickIsHaptic) { RET(0); }
IMP(SDL_JoystickName) { static u32 s; if (!s) s = guest_string("Generic X-Box pad"); RET(s); }
IMP(SDL_JoystickNumAxes) { RET(6); }
IMP(SDL_JoystickNumButtons) { RET(15); }
IMP(SDL_JoystickNumHats) { RET(0); }
IMP(SDL_JoystickGetAxis) { RET(0); }
IMP(SDL_JoystickGetButton) { RET(pressed(A(1))); }
IMP(SDL_JoystickGetHat) { RET(0); }
