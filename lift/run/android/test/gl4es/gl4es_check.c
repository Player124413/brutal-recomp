/* gl4es through our glue, on a PC, without EGL and without a phone.
 *
 * What it checks (and why each one matters):
 *
 *  - the names the game needs are answered *before* a context exists. The game
 *    resolves its GL imports at the start, when there is no EGL surface yet; a
 *    name that is missing then is a hard crash, not a slow frame.
 *  - android_gl4es_init() does nothing (and does not touch the driver) without a
 *    current context, because gl4es queries the driver when it starts itself.
 *  - a name gl4es does not know comes back empty, so that gl/real.c asks the
 *    driver for it instead.
 *  - GL4ES=0 turns the whole thing off, which is the switch back to the built-in
     emulation (gl/compat.c).
 *  - the glue tells gl4es which GLES the context is (gl4es_es_level, gl4es_glue.h): on
     "ES 2" gl4es leaves the draw buffers at one, and gl_FragData[1] then dies in the
     driver with "array index out of range '1'" — the phone log's shader error.
 *
 * The ARB program entry points are deliberately *not* in the list: gl4es only
 * answers those once it has seen the driver (hardext.esversion > 1, gl_lookup.c),
 * that is after android_gl4es_init(). real.c resolves a name on its first call,
 * which is always after make_current() has initialised gl4es — the check below
 * pins that behaviour down so that a change in gl4es shows up here.
 *
 * Usage: gl4es_check [off]        (the script runs it both ways)
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <EGL/egl.h>
#include "glx/hardext.h"
#include "gl/shaderconv.h"

void *fake_eglGetProcAddress(const char *name);
int fake_calls(void);
int android_window_size(int *w, int *h);
int android_window_draw_size(int *w, int *h);

/* the two EGL entry points the glue uses */
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
    return (__eglMustCastToProperFunctionPointerType)fake_eglGetProcAddress(name);
}
static int have_context;
EGLContext eglGetCurrentContext(void) {
    static int dummy;
    return have_context ? (EGLContext)&dummy : EGL_NO_CONTEXT;
}

int android_window_size(int *w, int *h) { *w = 2400; *h = 1080; return 0; }
/* the buffer is the RES size, the window is bigger: only this one may reach gl4es */
int android_window_draw_size(int *w, int *h) { *w = 1600; *h = 720; return 0; }

/* the glue */
int android_gl4es_enabled(void);
int gl4es_es_level(const char *version);
int android_gl4es_init(void);
void *android_gl4es_address(const char *name);
void android_gl4es_pre_swap(void);
void android_gl4es_post_swap(void);

static int failures;
static void ok(int condition, const char *what) {
    if (!condition) { printf("  FAILED: %s\n", what); failures++; }
}

static const char *const must_resolve[] = {
    /* the calls the game makes every frame, in the order it makes them */
    "glBindTexture", "glTexImage2D", "glTexSubImage2D", "glDrawElements", "glEnable",
    "glDisable", "glVertexPointer", "glColorPointer", "glTexCoordPointer",
    "glMatrixMode", "glLoadIdentity", "glLoadMatrixf", "glMultMatrixf", "glPushMatrix",
    "glPopMatrix", "glBegin", "glEnd", "glVertex3f", "glAlphaFunc", "glBlendFunc",
    "glDepthFunc", "glCullFace", "glFogf", "glLightfv", "glMaterialfv", "glShadeModel",
    "glPushAttrib", "glPopAttrib", "glClientActiveTexture", "glActiveTexture",
    "glGenTextures", "glGenBuffers", "glBindBuffer", "glBufferData", "glMapBuffer",
    "glUnmapBuffer", "glCompressedTexImage2D", "glGetIntegerv", "glGetError",
    "glReadPixels", "glViewport", "glScissor", "glClear", "glClearColor",
    /* shaders: the game is a 2009 title, GLSL 1.20 with a compatibility profile */
    "glCreateShader", "glShaderSource", "glCompileShader", "glCreateProgram",
    "glAttachShader", "glLinkProgram", "glUseProgram", "glGetUniformLocation",
    "glUniform1i", "glUniform4fv", "glVertexAttribPointer", "glEnableVertexAttribArray",
    /* framebuffers */
    "glGenFramebuffers", "glBindFramebuffer", "glFramebufferTexture2D",
    "glCheckFramebufferStatus", "glGenRenderbuffers", "glRenderbufferStorage",
    "glFramebufferRenderbuffer", "glDeleteFramebuffers",
};

/* Names gl4es cannot answer before it has met the driver, so gl/real.c has to fall
   through to eglGetProcAddress for them. Once gl4es has started it answers
   glBlitFramebuffer itself (gl_lookup.c: `if(hardext.fbo)`), which is fine — the
   point here is only that the fallback exists and is reached. */
static const char *const not_before_init[] = { "glBlitFramebuffer" };

int main(int argc, char **argv) {
    int off = argc > 1 && !strcmp(argv[1], "off");
    if (off) setenv("GL4ES", "0", 1); /* the switch, before the glue looks at it */
    printf("gl4es, glue check (%s)\n", off ? "GL4ES=0" : "default");

    if (off) {
        /* the switch back to the built-in emulation, as platform_start() would set it */
        ok(!android_gl4es_enabled(), "GL4ES=0 disables gl4es");
        ok(android_gl4es_address("glBindTexture") == 0, "no gl4es names with GL4ES=0");
        ok(android_gl4es_init() == 0, "no initialisation with GL4ES=0");
        android_gl4es_pre_swap();
        android_gl4es_post_swap();
        ok(fake_calls() == 0, "the swap hooks are empty with GL4ES=0");
        printf("%s\n", failures ? "FAILED" : "ok");
        return failures ? 1 : 0;
    }

    ok(android_gl4es_enabled(), "gl4es is on by default");
    /* no context yet: exactly the state the game starts in */
    ok(android_gl4es_init() == 0, "init waits for a context");
    ok(fake_calls() == 0, "the driver is not touched before a context exists");

    for (unsigned i = 0; i < sizeof must_resolve / sizeof *must_resolve; i++)
        if (!android_gl4es_address(must_resolve[i])) {
            printf("  not answered: %s\n", must_resolve[i]);
            failures++;
        }
    ok(fake_calls() == 0, "no driver calls while answering names");

    ok(android_gl4es_address("glThisIsNotAFunction") == 0, "an unknown name comes back empty");
    for (unsigned i = 0; i < sizeof not_before_init / sizeof *not_before_init; i++)
        if (android_gl4es_address(not_before_init[i])) {
            printf("  answered before init, expected the driver to: %s\n", not_before_init[i]);
            failures++;
        }

    /* The swap hooks real.c and window.c call around the present: before gl4es has
       started there is nothing to end, and they must not reach for the driver. */
    android_gl4es_pre_swap();
    android_gl4es_post_swap();
    ok(fake_calls() == 0, "the swap hooks do nothing before init");

    /* gl4es answers the ARB program entry points only after it has seen the driver
       (gl_lookup.c: `if (hardext.esversion>1)`), and real.c resolves a name on its
       first call — which is after make_current(). Both are pinned down here. */
    ok(android_gl4es_address("glProgramStringARB") == 0,
       "ARB programs are answered after init, not before");
    ok(android_gl4es_address("glProgramEnvParameter4fvARB") == 0,
       "ARB program parameters are answered after init, not before");

    /* Which GLES the glue tells gl4es (gl4es_es_level, gl4es_glue.h). gl4es built for
       Android assumes ES 1.1 when nobody says otherwise, and on 1.1 it tells the game
       "OpenGL 1.5" and does not count the draw buffers, so a shader that writes
       gl_FragData[1] is compiled into a driver that sizes the array to one element:
       "array index out of range '1'" in the phone log. The glue fills in what the
       context says. The full initialisation that consumes it needs a real driver and
       is checked on the phone (docs/android.md). */
    ok(gl4es_es_level("OpenGL ES 3.2 v1.r32p1") == 3, "ES 3.2 is told to gl4es as 3");
    ok(gl4es_es_level("OpenGL ES 3.0 fake") == 3, "ES 3.0 is told to gl4es as 3");
    ok(gl4es_es_level("OpenGL ES 2.0 v1.r7p0") == 2, "ES 2.0 is told to gl4es as 2");
    ok(gl4es_es_level("OpenGL ES-CM 1.1") == 2, "ES 1.1 is never passed on as 1");
    ok(gl4es_es_level(0) == 2, "a driver that says nothing gets ES 2.0");

    have_context = 1;
    ok(android_gl4es_init() == 1, "initialise with a current ES3 context");
    typedef void (*get_integer_fn)(unsigned, int *);
    get_integer_fn get_integer = (get_integer_fn)android_gl4es_address("glGetIntegerv");
    int buffers = 0;
    if (get_integer) get_integer(0x8825, &buffers);
    ok(buffers > 1, "GL query reports multiple draw buffers");
    ok(hardext.esversion == 3 && hardext.maxdrawbuffers == 4 && hardext.maxcolorattach == 4,
       "full init keeps ES3 and four targets inside the shader converter");
    shaderconv_need_t need = {0};
    char *shader = ConvertShader("void main() { gl_FragData[0]=vec4(1.0); gl_FragData[3]=vec4(0.0); }", 0, &need);
    ok(shader && strstr(shader, "#extension GL_EXT_draw_buffers"),
       "full init enables MRT in actual converted shader");
    free(shader);
    printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
