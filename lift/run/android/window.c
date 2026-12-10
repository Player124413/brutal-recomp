/* The SDL layer on Android, in place of linux/window.c: there is no SDL on the
   phone, so the imports the game uses are overridden here.

   What is different from the desktop and the Switch build:
   - no window is created by the game: the Activity owns the Surface and hands the
     ANativeWindow over (gl/egl_android.c);
   - the game's controllers are the touch overlay and a real pad, both folded into
     one virtual pad by input.c;
   - presenting is eglSwapBuffers on the GL thread, with the surface replaced when
     the Activity comes back.
   Everything else (contexts, threads, the GL queue, the state cache) is the same
   code as on the other platforms: gl/real.c, gl/thread.c, gl/cache.c. */
#define _GNU_SOURCE
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <android/log.h>
#include "android.h"
#include "gl.h"
#include "input.h"
#include "runtime.h"
#include "config.h"
#include "gl4es_glue.h"

#define TAG "brutal-window"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

/* gl/thread.c */
extern int gl_threading, gl_queue;
int gl_queued_here(void);
void gl_finish_queue(void);
void gl_thread_start(void (*start)(void));
void gl_host(void (*fn)(void), int wait);
void gl_cache_new_context(void);
/* gl/egl_android.c */
#include "gl/egl_android.h"

static u32 window_handle;
static int swap_interval_wanted = 1;

/* The game keeps handles of SDL objects in its own memory: one is enough here */
static u32 keep_handle(void) {
    static u32 handle;
    if (!handle) handle = heap_alloc(16, 16);
    return handle;
}

static void w_SDL_CreateWindow(Cpu *c) { /* title, x, y, w, h, flags */
    if (!window_handle) window_handle = keep_handle();
    RET(window_handle);
}

static void w_SDL_GL_CreateContext(Cpu *c) {
    gl_cache_new_context();
    if (gl_queue) die(c, "GLTHREAD=1 works with one context, the game made a second one");
    RET(gl_create_context());
}
static void w_SDL_GL_MakeCurrent(Cpu *c) {
    gl_cache_new_context();
    /* the game passes the context to another of its threads: the GL thread keeps it */
    if (gl_queued_here()) { gl_finish_queue(); RET(0); return; }
    RET(gl_make_current(A(1)));
}
static void apply_interval(void) { android_egl_swap_interval(swap_interval_wanted); }
static void w_SDL_GL_SetSwapInterval(Cpu *c) {
    swap_interval_wanted = A(0) ? 1 : 0;
    /* the surface belongs to the GL thread once GLTHREAD=1, so the change is asked
       of it there */
    if (gl_queued_here()) { gl_host(apply_interval, 1); RET(0); return; }
    android_egl_swap_interval(swap_interval_wanted);
    RET(0);
}
static void present(void) {
    /* gl4es ends the frame here: with LIBGL_FB=1/2 it blits its own framebuffer
       onto ours, and either way it wants to know the frame is over */
    android_gl4es_pre_swap();
    /* the surface may have gone (home button, screen off): wait here rather than
       draw into nothing; the Activity brings a new window when it comes back */
    for (int waits = 0; android_egl_present() == 1; waits++) {
        if (android_input_should_quit()) break;
        android_egl_wait_for_window(waits < 100 ? 1 : 8);
    }
    android_gl4es_post_swap();
}
static unsigned long long presented; /* frames the GL thread has shown */
static void w_SDL_GL_SwapWindow(Cpu *c) {
    (void)c;
    if (!gl_queued_here()) {
        frame_stats();
        gl_swap();
        unsigned long long t0 = time_ns();
        present();
        swap_spent += time_ns() - t0;
        __atomic_add_fetch(&presented, 1, __ATOMIC_RELEASE);
        return;
    }
    /* the game may be one frame ahead of the GL thread, not more */
    static unsigned long long submitted;
    frame_stats();
    gl_host(present, 0);
    submitted++;
    while (__atomic_load_n(&presented, __ATOMIC_ACQUIRE) + 1 < submitted) usleep(200);
}

static void w_SDL_ShowMessageBox(Cpu *c) {
    LOGI("message box: %s: %s", A(0) ? (char *)host_ptr(rd32(A(0) + 8)) : "",
         A(0) ? (char *)host_ptr(rd32(A(0) + 12)) : "");
    if (A(1)) wr32(A(1), 0);
}
static void w_SDL_Quit(Cpu *c) { (void)c; android_game_request_quit(); }

/* ---- events and the pad ---- */
static void w_SDL_PollEvent(Cpu *c) {
    static int announced;
    if (!announced) { /* the game wants to know a controller exists before it reads it */
        announced = 1;
        if (A(0)) {
            memset(P(0), 0, 56);
            wr32(A(0), 0x653); /* SDL_CONTROLLERDEVICEADDED */
            wr32(A(0) + 8, 0); /* which */
            RET(1);
            return;
        }
    }
    RET(0);
}
static void w_SDL_NumJoysticks(Cpu *c) { RET(android_pad_connected() ? 1 : 0); }
static void w_SDL_IsGameController(Cpu *c) { RET(android_pad_connected()); }
static void w_SDL_GameControllerOpen(Cpu *c) { RET(keep_handle()); }
static void w_SDL_GameControllerGetAttached(Cpu *c) { RET(1); }
static void w_SDL_GameControllerGetJoystick(Cpu *c) { RET(A(0)); }
static void w_SDL_GameControllerName(Cpu *c) {
    static u32 s;
    if (!s) { s = heap_alloc(32, 16); strcpy((char *)host_ptr(s), "Touch controls"); }
    RET(s);
}
static void w_SDL_GameControllerGetAxis(Cpu *c) {
    /* SDL wants -32768..32767; the pad state holds thousandths of that */
    long v = android_pad_axis((int)A(1));
    RET((s32)(v * 32767 / 1000));
}
static void w_SDL_GameControllerGetButton(Cpu *c) { RET(android_pad_button((int)A(1))); }
static void w_SDL_JoystickInstanceID(Cpu *c) { RET(0); }
static void w_SDL_JoystickName(Cpu *c) { RET(0); }
static void w_SDL_JoystickIsHaptic(Cpu *c) { RET(0); }
static void w_SDL_GetKeyboardState(Cpu *c) {
    static u32 keys;
    if (!keys) { keys = heap_alloc(512, 16); memset(host_ptr(keys), 0, 512); }
    if (A(0)) wr32(A(0), 512);
    RET(keys);
}

void host_setup(void) {
    if (!getenv("ANDROID")) return;
    android_pad_set(0, 0, 0, 0, 0, 0, 0); /* sticks centred, nothing pressed */
    /* the game asks about controllers before it opens a window, so this runs at
       once, before anything is drawn (main.c calls host_setup early) */
    android_egl_swap_interval(android_config.vsync);
#define USE(name) override_import(#name, w_##name);
    USE(SDL_CreateWindow) USE(SDL_GL_CreateContext) USE(SDL_GL_MakeCurrent)
    USE(SDL_GL_SwapWindow) USE(SDL_GL_SetSwapInterval) USE(SDL_PollEvent)
    USE(SDL_GetKeyboardState) USE(SDL_NumJoysticks) USE(SDL_IsGameController)
    USE(SDL_GameControllerOpen) USE(SDL_GameControllerGetAttached) USE(SDL_GameControllerGetJoystick)
    USE(SDL_GameControllerName) USE(SDL_GameControllerGetAxis) USE(SDL_GameControllerGetButton)
    USE(SDL_JoystickInstanceID) USE(SDL_JoystickName) USE(SDL_JoystickIsHaptic)
    USE(SDL_ShowMessageBox) USE(SDL_Quit)
}

/* The game closing its window: stop the sound device and let the Activity close. */
void android_window_quit(void) {
    android_audio_stop();
}

/* called by jni.c when the Activity comes or goes; RES is handed to the EGL layer
   here, because the size the game draws at is not the size of the view */
void android_window_surface_changed(ANativeWindow *window) {
    int w = 0, h = 0;
    if (android_config.res[0]) sscanf(android_config.res, "%dx%d", &w, &h);
    if (w < 320 || h < 180) w = h = 0; /* "auto" or nonsense: the window's own size */
    android_egl_set_buffer_size(w, h);
    android_egl_set_window(window);
    if (window) android_window_set_rate(android_config.refresh);
}
