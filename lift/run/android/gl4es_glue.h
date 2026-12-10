/* gl4es, glued onto the Android layer: desktop OpenGL 2.x on OpenGL ES 3.00.
 *
 * The game was written for desktop GL with the compatibility profile (GLSL 1.20,
 * ARB assembly programs, the fixed-function pipeline, matrix stacks, S3TC
 * textures). gl4es translates all of that to GLES, and it is the same library
 * emulators and other ports use, so it has been tested on far more than one game.
 *
 * Why it is a static library with NO_LOADER and NOEGL:
 *   - the EGL context and the surface are ours (gl/egl_android.c): the Activity
 *     gives a window, it goes away and comes back, the buffer is scaled by the
 *     compositor. gl4es is told the surface itself only through the current
 *     context, and its size through set_getmainfbsize().
 *   - with NO_LOADER gl4es does not dlopen libGLESv2 itself: it asks us for the
 *     entry points through set_getprocaddress(eglGetProcAddress), which is the
 *     driver's own answer and therefore the one that matches our context.
 *
 * The name lookups land in gl/real.c (gl_address), which asks here first. What
 * gl4es does not know is still answered by the driver, so nothing that used to
 * work stops working.
 *
 * GL4ES=0 at run time puts the built-in emulation (gl/compat.c) back in front:
 * both are compiled in, and the launcher or a shell can switch without a rebuild.
 */
#ifndef ANDROID_GL4ES_H
#define ANDROID_GL4ES_H

/* Is gl4es the layer in front of the driver? (GL4ES=0 turns it off.) */
int android_gl4es_enabled(void);

/* Call with a GLES context current, once, before the first GL call. Idempotent:
 * a second call does nothing. Without a context it does nothing and returns 0,
 * and the first android_gl4es_address() after one is made current does the work. */
int android_gl4es_init(void);

/* Which GLES the glue tells gl4es the context is, from the driver's GL_VERSION ("3"
 * for ES 3.x, "2" otherwise). Exposed for the host check: gl4es is built for Android
 * with DEFAULT_ES 1, and being told "1" makes it report OpenGL 1.5 to the game and
 * leave the draw buffers at one, which is what breaks gl_FragData[1]. */
int gl4es_es_level(const char *version);

/* The function the name means, or 0. Falls back to nothing: the caller asks the
 * driver next. */
void *android_gl4es_address(const char *name);

/* Called when a new context is made current: gl4es keeps state per context, and
 * the game only ever makes one, but a reset is cheap and honest. */
void android_gl4es_new_context(void);

/* Around our swap, on the GL thread. Empty unless LIBGL_FB asked gl4es to keep a
 * framebuffer of its own: then these are where it blits that to the screen and
 * binds it again for the next frame. With the default (LIBGL_FB=0) they only end
 * the frame in gl4es, which it wants anyway. */
void android_gl4es_pre_swap(void);
void android_gl4es_post_swap(void);

#endif
