/* A pretend GLES driver, so that gl4es and the glue can be run on a PC:
   it answers glGetString with something plausible and every other call with 0. */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLubyte;
typedef float GLfloat;
typedef void GLvoid;

static int calls;
#define BUMP_CALLS calls++

/* stub bodies: one per signature family, returning 0 */
#define STUB0(n) static void n(void) { BUMP_CALLS; }
#define STUB1(n) static void n(void *a) { (void)a; BUMP_CALLS; }
#define STUB4(n) static void n(void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; BUMP_CALLS; }
STUB0(s_noargs) STUB1(s_1) STUB4(s_4)

static const GLubyte *fake_glGetString(GLenum name) {
    switch (name) {
    case 0x1F00: return (const GLubyte *)"fake";            /* VENDOR */
    case 0x1F01: return (const GLubyte *)"Fake GLES";       /* RENDERER */
    case 0x1F02: return (const GLubyte *)"OpenGL ES 3.0 fake"; /* VERSION */
    case 0x8B8C: return (const GLubyte *)"OpenGL ES GLSL ES 3.00"; /* SHADING_LANGUAGE_VERSION */
    case 0x1F03: return (const GLubyte *)"fake fake fake";  /* EXTENSIONS */
    }
    return (const GLubyte *)"";
}
static void fake_glGetIntegerv(GLenum pname, GLint *data) { (void)pname; if (data) for (int i = 0; i < ((pname == 0x0BA2 || pname == 0x0C10) ? 4 : (pname == 0x0D3A ? 2 : 1)); i++) data[i] = 4; BUMP_CALLS; }
static void fake_glGetFloatv(GLenum pname, GLfloat *data) { (void)pname; if (data) for (int i = 0; i < (pname == 0x846E ? 2 : 1); i++) data[i] = 1.0f; BUMP_CALLS; }
static void fake_glGetBooleanv(GLenum pname, GLubyte *data) { (void)pname; if (data) for (int i = 0; i < 1; i++) data[i] = 1; BUMP_CALLS; }

static GLenum fake_glGetError(void) { return 0; }
static GLuint fake_glCreateShader(GLenum type) { (void)type; return 1; }
static void fake_glGetShaderiv(GLuint shader, GLenum pname, GLint *value) {
    (void)shader; (void)pname; *value = 0; /* no optional GLSL dialects */
}

static const struct { const char *name; void *fn; } table[] = {
    {"glGetError", (void *)fake_glGetError},
    {"glCreateShader", (void *)fake_glCreateShader},
    {"glGetShaderiv", (void *)fake_glGetShaderiv},
    {"glGetString", (void *)fake_glGetString},
    {"glGetIntegerv", (void *)fake_glGetIntegerv},
    {"glGetFloatv", (void *)fake_glGetFloatv},
    {"glGetBooleanv", (void *)fake_glGetBooleanv},
    {"glGetStringi", (void *)s_4},
};

static unsigned next_stub;
const char *fake_last_name;
void *fake_eglGetProcAddress(const char *name) {
    fake_last_name = name;
    for (unsigned i = 0; i < sizeof table / sizeof *table; i++)
        if (!strcmp(table[i].name, name)) return table[i].fn;
    /* everything else: a stub that does nothing, cycling through a few shapes */
    switch ((next_stub++) % 3) {
    case 0: return (void *)s_noargs;
    case 1: return (void *)s_1;
    default: return (void *)s_4;
    }
}
int fake_calls(void) { return calls; }

/* The NDK's log, printed instead (gl4es is built with USE_ANDROID_LOG). */
#include <stdarg.h>
int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap) {
    (void)prio;
    fprintf(stderr, "[%s] ", tag);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    return 0;
}
