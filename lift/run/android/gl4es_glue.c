/* The glue between gl4es and our EGL layer: see gl4es_glue.h. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <android/log.h>
#include "egl_android.h" /* android_window_draw_size() */
#include "gl4es_glue.h"

#define TAG "brutal-gl4es"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

#ifdef GL4ES

/* The callbacks a host has to hand over when gl4es is built without its own loader
   and without its own EGL (NO_LOADER, NOEGL). Included by path on purpose: gl4es
   ships its own EGL/GLES headers, and those must not shadow the Android platform's
   ones for the rest of the build. */
#include "../../../third_party/gl4es/include/gl4esinit.h"

static int inited, enabled = -1;

/* What gl4es asks for a name: the driver's own answer for the context that is
   current, so the entry points are the ones the EGL surface belongs to. */
static void *get_proc(const char *name) {
    return (void *)eglGetProcAddress(name);
}

/* How big the buffer under the context is — the size the game draws at (RES), which
   is what ANativeWindow_setBuffersGeometry made the surface. gl4es needs it when it
   renders into a framebuffer of its own and has to blit the result to the screen
   (LIBGL_FB=1/2), and for the scissor box of the back buffer. The window itself is
   larger on most phones; that difference is the compositor's business, not gl4es's. */
static void get_main_fb_size(int *width, int *height) {
    int w = 0, h = 0;
    android_window_draw_size(&w, &h);
    if (w < 1 || h < 1) { w = 1280; h = 720; }
    *width = w;
    *height = h;
}

int android_gl4es_enabled(void) {
    if (enabled < 0) {
        const char *v = getenv("GL4ES");
        /* default on; GL4ES=0 (or "compat", or "off") puts the built-in emulation
           of gl/compat.c back in front, without a rebuild */
        enabled = 1;
        if (v && (!strcmp(v, "0") || !strcmp(v, "compat") || !strcasecmp(v, "off"))) {
            enabled = 0;
            LOGI("gl4es off (GL4ES=%s): the built-in emulation is used", v);
        }
    }
    return enabled;
}

int android_gl4es_init(void) {
    if (inited) return 1;
    if (eglGetCurrentContext() == EGL_NO_CONTEXT) {
        /* The game asks for names before it makes a context current. Until then only
           the names gl4es answers without a driver exist — that is the core, not the
           ARB program entry points, which hang off hardext.esversion>1 and appear
           only after this function has run (test/check_gl4es.sh pins both). The
           initialisation waits for the context; real.c calls this from
           make_current(), which runs before the game's first GL call. */
        return 0;
    }
    set_getprocaddress(get_proc);
    set_getmainfbsize(get_main_fb_size);
    initialize_gl4es();
    inited = 1;
    LOGI("gl4es initialised on the current ES context");
    /* gl4es has its own switches in the environment (LIBGL_*); the ones that
       matter on a phone are in docs/android.md */
    if (getenv("LIBGL_FB")) LOGI("LIBGL_FB=%s", getenv("LIBGL_FB"));
    return 1;
}

void android_gl4es_new_context(void) {
    /* One context per process here: the game makes one and hands it between its
       threads, and real.c refuses a second one while the GL thread owns the first
       (the GL state of the two would be the same object in gl4es). */
    android_gl4es_init();
}

/* gl4es exports these for hosts that do their own swap — gl4esinit.h does not list
   them, they are for the normal "libGL does glXSwapBuffers" case. */
void gl4es_pre_swap(void);
void gl4es_post_swap(void);

void android_gl4es_pre_swap(void) {
    if (inited && android_gl4es_enabled()) gl4es_pre_swap();
}
void android_gl4es_post_swap(void) {
    if (inited && android_gl4es_enabled()) gl4es_post_swap();
}

void *android_gl4es_address(const char *name) {
    if (!android_gl4es_enabled()) return 0;
    android_gl4es_init(); /* a no-op without a context, see above */
    return gl4es_GetProcAddress(name); /* 0: not a gl4es name, the driver answers it */
}

#else /* this build has no gl4es: the built-in emulation is all there is */

int android_gl4es_enabled(void) { return 0; }
int android_gl4es_init(void) { return 0; }
void android_gl4es_new_context(void) {}
/* gl4es exports these for hosts that do their own swap — gl4esinit.h does not list
   them, they are for the normal "libGL does glXSwapBuffers" case. */
void gl4es_pre_swap(void);
void gl4es_post_swap(void);

void android_gl4es_pre_swap(void) {
    if (inited && android_gl4es_enabled()) gl4es_pre_swap();
}
void android_gl4es_post_swap(void) {
    if (inited && android_gl4es_enabled()) gl4es_post_swap();
}

void *android_gl4es_address(const char *name) { (void)name; return 0; }

#endif
