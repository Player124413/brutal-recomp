/* egl_android.c: see egl_android.h. */
#define _GNU_SOURCE
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <android/log.h>
#include "egl_android.h"

#define TAG "brutal-gl"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x0040
#endif

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow *window;      /* the window the UI thread handed over */
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLConfig config;
static EGLSurface surface = EGL_NO_SURFACE;
static EGLContext current = EGL_NO_CONTEXT; /* only touched on the GL thread */
static int dirty = 1, swap_interval = 1, width, height, rate;
static int buffer_w, buffer_h; /* the size the game draws at (RES): the window is scaled to it */

int android_egl_set_window(ANativeWindow *w) {
    pthread_mutex_lock(&lock);
    if (w) ANativeWindow_acquire(w);
    if (window) ANativeWindow_release(window);
    window = w;
    if (w) {
        width = ANativeWindow_getWidth(w);
        height = ANativeWindow_getHeight(w);
    }
    dirty = 1;
    pthread_mutex_unlock(&lock);
    return w ? 0 : -1;
}
void android_egl_set_buffer_size(int w, int h) {
    pthread_mutex_lock(&lock);
    if (w != buffer_w || h != buffer_h) {
        buffer_w = w;
        buffer_h = h;
        dirty = 1; /* the surface has to be made again with the new size */
    }
    pthread_mutex_unlock(&lock);
}
void android_window_size(int *w, int *h) {
    pthread_mutex_lock(&lock);
    *w = width;
    *h = height;
    pthread_mutex_unlock(&lock);
}
/* The size of the default framebuffer, which is the buffer geometry, not the window:
   gl4es asks for it when it renders into an FBO of its own (LIBGL_FB) and has to
   blit that to the screen, and for the scissor box of the back buffer. */
void android_window_draw_size(int *w, int *h) {
    pthread_mutex_lock(&lock);
    int bw = buffer_w, bh = buffer_h;
    *w = bw > 0 ? bw : width;
    *h = bh > 0 ? bh : height;
    pthread_mutex_unlock(&lock);
}
int android_window_rate(void) {
    pthread_mutex_lock(&lock);
    int r = rate;
    pthread_mutex_unlock(&lock);
    return r;
}
void android_window_set_rate(int hz) {
    pthread_mutex_lock(&lock);
    rate = hz;
    pthread_mutex_unlock(&lock);
}

EGLDisplay android_egl_display(void) {
    if (display != EGL_NO_DISPLAY) return display;
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) { LOGE("EGL: no display"); return EGL_NO_DISPLAY; }
    EGLint major = 0, minor = 0;
    if (!eglInitialize(display, &major, &minor)) { LOGE("EGL: initialize failed %x", eglGetError()); display = EGL_NO_DISPLAY; return display; }
    if (!eglBindAPI(EGL_OPENGL_ES_API)) LOGE("EGL: no OpenGL ES");
    static const EGLint attributes[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
        EGL_NONE
    };
    EGLint n = 0;
    if (!eglChooseConfig(display, attributes, &config, 1, &n) || !n) {
        /* very old drivers: try without asking for ES 3.00 */
        const EGLint fallback[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                                   EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 16, EGL_NONE};
        if (!eglChooseConfig(display, fallback, &config, 1, &n) || !n) {
            LOGE("EGL: no config at all (%x)", eglGetError());
            return EGL_NO_DISPLAY;
        }
        LOGE("EGL: no OpenGL ES 3.00 config; the game will not draw correctly");
    }
    LOGI("EGL %d.%d, config %d", (int)major, (int)minor, (int)n);
    return display;
}
EGLConfig android_egl_config(void) { return config; }

EGLSurface android_egl_create_surface(void) {
    EGLDisplay d = android_egl_display();
    if (d == EGL_NO_DISPLAY) return EGL_NO_SURFACE;
    pthread_mutex_lock(&lock);
    ANativeWindow *w = window;
    if (w) ANativeWindow_acquire(w); /* keep it while the surface is made */
    int have = w != 0;
    pthread_mutex_unlock(&lock);
    EGLSurface s = EGL_NO_SURFACE;
    if (have) {
        pthread_mutex_lock(&lock);
        int bw = buffer_w, bh = buffer_h;
        pthread_mutex_unlock(&lock);
        /* The game draws at RES (screen_size() in imports_sdl.c) and the compositor
           stretches the buffer over the view: no letterbox, no second blit. */
        if (bw > 0 && bh > 0) {
            int r = ANativeWindow_setBuffersGeometry(w, bw, bh, WINDOW_FORMAT_RGBA_8888);
            if (r) LOGE("EGL: buffers geometry %dx%d refused (%d)", bw, bh, r);
        }
        s = eglCreateWindowSurface(d, config, w, 0);
        ANativeWindow_release(w);
        if (s == EGL_NO_SURFACE) LOGE("EGL: window surface failed (%x)", eglGetError());
    }
    if (s == EGL_NO_SURFACE) {
        /* before the window exists: a small pbuffer, so that the game's first frame
           is not lost; it is replaced as soon as the window is there */
        const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        s = eglCreatePbufferSurface(d, config, size);
        if (s == EGL_NO_SURFACE) LOGE("EGL: pbuffer surface failed (%x)", eglGetError());
    }
    return s;
}
void android_egl_note_context(EGLContext context) { current = context; }
void android_egl_swap_interval(int interval) {
    swap_interval = interval ? 1 : 0;
    EGLDisplay d = android_egl_display();
    if (d != EGL_NO_DISPLAY && surface != EGL_NO_SURFACE) eglSwapInterval(d, swap_interval);
}
int android_egl_wait_for_window(int milliseconds) {
    pthread_mutex_lock(&lock);
    int have = window != 0;
    pthread_mutex_unlock(&lock);
    if (have) return 0;
    usleep((useconds_t)milliseconds * 1000);
    pthread_mutex_lock(&lock);
    have = window != 0;
    pthread_mutex_unlock(&lock);
    return have ? 0 : -1;
}
static void remake(void) {
    EGLDisplay d = android_egl_display();
    if (d == EGL_NO_DISPLAY) return;
    /* the context this thread has is the one the new surface belongs to: the game
       moves it between its threads with SDL_GL_MakeCurrent, so the remembered one
       (android_egl_note_context) is only the fallback */
    EGLContext ctx = eglGetCurrentContext();
    if (ctx == EGL_NO_CONTEXT) ctx = current;
    if (surface != EGL_NO_SURFACE) {
        eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx != EGL_NO_CONTEXT ? ctx : EGL_NO_CONTEXT);
        eglDestroySurface(d, surface);
        surface = EGL_NO_SURFACE;
    }
    surface = android_egl_create_surface();
    if (surface != EGL_NO_SURFACE && ctx != EGL_NO_CONTEXT)
        eglMakeCurrent(d, surface, surface, ctx);
    eglSwapInterval(d, swap_interval);
    dirty = 0;
}
int android_egl_present(void) {
    EGLDisplay d = android_egl_display();
    if (d == EGL_NO_DISPLAY) return -1;
    pthread_mutex_lock(&lock);
    int have = window != 0, must = dirty;
    pthread_mutex_unlock(&lock);
    if (!have) {
        /* nothing to draw into: the game waits here instead of burning battery */
        return 1;
    }
    if (must || surface == EGL_NO_SURFACE) remake();
    if (surface == EGL_NO_SURFACE) return -1;
    eglSwapBuffers(d, surface);
    return 0;
}
void android_egl_shutdown(void) {
    EGLDisplay d = display;
    if (d == EGL_NO_DISPLAY) return;
    if (surface != EGL_NO_SURFACE) eglDestroySurface(d, surface);
    surface = EGL_NO_SURFACE;
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglTerminate(d);
    display = EGL_NO_DISPLAY;
    pthread_mutex_lock(&lock);
    if (window) { ANativeWindow_release(window); window = 0; }
    pthread_mutex_unlock(&lock);
}
