/* The EGL surface under the game's OpenGL ES context on Android: the window comes
   and goes (home button, screen off, rotation), the context stays.

   The window is handed over from the UI thread, the surface is created and
   replaced on the GL thread (which is where the context is current), so the two
   never race: a new window only sets a flag. */
#ifndef EGL_ANDROID_H
#define EGL_ANDROID_H
#include <EGL/egl.h>
#include <android/native_window.h>

/* UI thread: a new window (takes its own reference) or none at all. */
int android_egl_set_window(ANativeWindow *window); /* returns the size through the next two */
void android_window_size(int *w, int *h);      /* the window, as the compositor sees it */
void android_window_draw_size(int *w, int *h); /* the buffer the game draws into (RES) */
int android_window_rate(void); /* Hz if the compositor told us, else 0 */
void android_window_set_rate(int hz);

/* The size the game draws at (RES), which is not the size of the view: a smaller
   buffer is scaled up by the compositor, exactly like a console scaling 720p to the
   television. 0x0 means "the size of the window". */
void android_egl_set_buffer_size(int w, int h);

/* GL thread: the display and the config, made once. */
EGLDisplay android_egl_display(void);
EGLConfig android_egl_config(void);
/* GL thread: a surface for the current window (tiny pbuffer if there is none yet). */
EGLSurface android_egl_create_surface(void);
/* GL thread: the context the calls are on, so that a new surface can be made current. */
void android_egl_note_context(EGLContext context);

/* GL thread, once per frame: replaces a stale surface, presents, keeps the frame
   from being drawn while the window is gone. Returns 0 if it presented. */
int android_egl_present(void);
void android_egl_swap_interval(int interval); /* 0: as fast as possible, 1: vsync */
int android_egl_wait_for_window(int milliseconds); /* 0: there is one */
void android_egl_shutdown(void);

#endif
