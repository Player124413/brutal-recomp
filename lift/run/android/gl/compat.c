/* compat.c: see compat.h. This is the file that makes a 2009 desktop GL game run
   on a phone's OpenGL ES 3.00 driver.

   How it is reached: gl/real.c resolves every entry point through gl_address(),
   and gl_address() asks gl_compat_address() first. The generated wrappers
   (gl/gen_gl.py) then call whatever came back with the desktop prototype, which is
   why every function here is written with the real prototype of the name it
   replaces. Anything that ES 3.00 has goes straight to the driver. */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <android/log.h>
#include "arbprog.h"
#include "compat.h"
#include "formats.h"
#include "glsl120_es300.h"
#include "../config.h"

#define TAG "brutal-gl"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

/* desktop names that GLES 3.00 headers do not have */
#ifndef GL_ALPHA_TEST
#define GL_ALPHA_TEST 0x0BC0
#endif
#define GL_VERTEX_PROGRAM_ARB 0x8620
#define GL_FRAGMENT_PROGRAM_ARB 0x8804
#define GL_PROGRAM_FORMAT_ASCII_ARB 0x8875
#define GL_PROGRAM_BINDING_ARB 0x8649
#define GL_PROJECTION 0x1701
#ifndef GLdouble
typedef double GLdouble; /* GLES headers have no double types */
typedef double GLclampd;
#endif
#ifndef GL_FILL
#define GL_FILL 0x1B02
#endif
#ifndef GL_READ_ONLY
#define GL_READ_ONLY 0x88B8
#define GL_WRITE_ONLY 0x88B9
#endif
#define GL_MODELVIEW 0x1700
#define GL_TEXTURE 0x1702
#define GL_PROGRAM_ERROR_POSITION_ARB 0x864B

/* ---- what could not be emulated, once per ten seconds ---- */
enum { MAX_REPORT = 48 };
static struct { char what[40]; unsigned long long calls; } unhandled[MAX_REPORT];
static int nunhandled;
static pthread_mutex_t report_lock = PTHREAD_MUTEX_INITIALIZER;
static void cannot(const char *what) {
    pthread_mutex_lock(&report_lock);
    for (int i = 0; i < nunhandled; i++)
        if (!strcmp(unhandled[i].what, what)) { unhandled[i].calls++; pthread_mutex_unlock(&report_lock); return; }
    if (nunhandled < MAX_REPORT) {
        snprintf(unhandled[nunhandled].what, sizeof unhandled[0].what, "%s", what);
        unhandled[nunhandled++].calls = 1;
        LOGW("%s: no GLES 3.00 equivalent, dropped", what);
    }
    pthread_mutex_unlock(&report_lock);
}
void gl_compat_report(unsigned frames) {
    pthread_mutex_lock(&report_lock);
    for (int i = 0; i < nunhandled; i++)
        if (unhandled[i].calls) {
            LOGW("not emulated: %s, %.1f calls per frame", unhandled[i].what,
                 frames ? (double)unhandled[i].calls / frames : 0);
            unhandled[i].calls = 0;
        }
    pthread_mutex_unlock(&report_lock);
}

/* ---- the matrix stacks (ARB programs read state.matrix.*) ---- */
enum { M_PROJECTION = 0, M_MODELVIEW = 1, M_TEXTURE = 2, M_MODES = 3 };
static float matrix[M_MODES][4][16];
static int matrix_top[M_MODES];
static int matrix_mode;
static void identity(float *m) {
    memset(m, 0, 16 * sizeof *m);
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}
static void mul4(float *out, const float *a, const float *b) { /* out = a * b, column major */
    float t[16];
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            t[c * 4 + r] = s;
        }
    memcpy(out, t, sizeof t);
}
static void reset_matrices(void) {
    for (int m = 0; m < M_MODES; m++) {
        matrix_top[m] = 1;
        identity(matrix[m][0]);
    }
    matrix_mode = M_MODELVIEW;
}

/* ---- alpha test (GLES has none; the shaders get it as uniforms) ---- */
static int alpha_test_on;
static GLenum alpha_func = GL_ALWAYS;
static float alpha_ref;

/* ---- shaders and programs ---- */
enum { SHADERS = 512, PROGRAMS = 512 };
typedef struct { GLuint id; int stage; char *source; } Shader;
static Shader shaders[SHADERS];
static int nshaders;

typedef struct {
    GLuint id;
    int from_arb;
    GLint loc_matrix[4], loc_local, loc_env, loc_sampler, loc_alpha_test, loc_alpha_ref;
} Program;
static Program programs[PROGRAMS];
static int nprograms;
static Program *current;
static int shaders_failed;

typedef struct {
    GLuint id;
    GLuint gl;
    int stage;
    int linked;
    ArbResult r;
    float local[32][4], env[32][4];
} ArbProgram;
enum { ARBS = 256 };
static ArbProgram arbs[ARBS];
static int narbs;
static ArbProgram *arb_bound[2];

static Shader *shader_of(GLuint id) {
    for (int i = 0; i < nshaders; i++)
        if (shaders[i].id == id) return &shaders[i];
    return 0;
}
static Program *program_of(GLuint id) {
    for (int i = 0; i < nprograms; i++)
        if (programs[i].id == id) return &programs[i];
    return 0;
}
static ArbProgram *arb_of(GLuint id) {
    for (int i = 0; i < narbs; i++)
        if (arbs[i].id == id) return &arbs[i];
    return 0;
}
static ArbProgram *arb_of_gl(GLuint gl) {
    for (int i = 0; i < narbs; i++)
        if (arbs[i].gl == gl) return &arbs[i];
    return 0;
}

/* ---- pushing the state the translated shaders expect ---- */
static void push_matrices(Program *p) {
    Program *was = current;
    (void)was;
    static float mvp[16];
    mul4(mvp, matrix[M_PROJECTION][matrix_top[M_PROJECTION] - 1], matrix[M_MODELVIEW][matrix_top[M_MODELVIEW] - 1]);
    const float *mats[4] = {mvp, matrix[M_MODELVIEW][matrix_top[M_MODELVIEW] - 1],
                            matrix[M_PROJECTION][matrix_top[M_PROJECTION] - 1],
                            matrix[M_TEXTURE][matrix_top[M_TEXTURE] - 1]};
    for (int i = 0; i < 4; i++)
        if (p->loc_matrix[i] >= 0) glUniformMatrix4fv(p->loc_matrix[i], 1, GL_FALSE, mats[i]);
}
static void push_alpha(Program *p) {
    if (p->loc_alpha_test >= 0) glUniform1i(p->loc_alpha_test, alpha_test_on ? (GLint)alpha_func : 0);
    if (p->loc_alpha_ref >= 0) glUniform1f(p->loc_alpha_ref, alpha_ref);
}
static void push_arb(Program *p) {
    ArbProgram *a = arb_of_gl(p->id);
    if (!a) return;
    if (p->loc_local >= 0) glUniform4fv(p->loc_local, 32, &a->local[0][0]);
    if (p->loc_env >= 0) glUniform4fv(p->loc_env, 32, &a->env[0][0]);
}
static void push_all(void) {
    if (!current) return;
    glUseProgram(current->id);
    push_matrices(current);
    push_alpha(current);
    push_arb(current);
}
/* what changes on the render thread while a program is bound */
static void state_changed(void) {
    if (current) push_all();
}

/* ---- shader cache (glProgramBinary is core in ES 3.00) ---- */
static unsigned long long fnv(const char *s, size_t n) {
    unsigned long long h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 1099511628211ull; }
    return h;
}
static void cache_path(char *out, size_t cap, unsigned long long hash) {
    snprintf(out, cap, "%s/%016llx.bin", android_config.cache[0] ? android_config.cache : ".", hash);
}
static void cache_store(GLuint program, unsigned long long hash) {
    if (!android_config.cache[0] || !hash) return;
    GLsizei size = 0;
    GLenum format = 0;
    glGetProgramBinary(program, 0, &size, &format, 0);
    if (size <= 0 || size > (1 << 20)) return;
    void *data = malloc((size_t)size);
    if (!data) return;
    GLsizei got = 0;
    glGetProgramBinary(program, size, &got, &format, data);
    if (got == size) {
        char path[640];
        cache_path(path, sizeof path, hash);
        FILE *f = fopen(path, "wb");
        if (f) {
            unsigned header[2] = {(unsigned)format, (unsigned)size};
            fwrite(header, sizeof header, 1, f);
            fwrite(data, 1, (size_t)size, f);
            fclose(f);
        }
    }
    free(data);
}
static int cache_load(GLuint program, unsigned long long hash) {
    if (!android_config.cache[0] || !hash) return 0;
    char path[640];
    cache_path(path, sizeof path, hash);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned header[2];
    if (fread(header, sizeof header, 1, f) != 1 || header[1] > (1 << 20)) { fclose(f); return 0; }
    void *data = malloc(header[1]);
    if (!data) { fclose(f); return 0; }
    int ok = fread(data, 1, header[1], f) == header[1];
    fclose(f);
    if (ok) glProgramBinary(program, (GLenum)header[0], data, (GLsizei)header[1]);
    free(data);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    return linked ? 1 : 0;
}

/* ---- programs ---- */
static void program_locations(Program *p) {
    static const char *names[4] = {"arb_matrix0", "arb_matrix1", "arb_matrix2", "arb_matrix3"};
    for (int i = 0; i < 4; i++) p->loc_matrix[i] = glGetUniformLocation(p->id, names[i]);
    p->loc_local = glGetUniformLocation(p->id, "arb_local");
    p->loc_env = glGetUniformLocation(p->id, "arb_env");
    p->loc_sampler = glGetUniformLocation(p->id, "arb_sampler");
    p->loc_alpha_test = glGetUniformLocation(p->id, GLES_ALPHA_TEST_UNIFORM);
    p->loc_alpha_ref = glGetUniformLocation(p->id, GLES_ALPHA_REF_UNIFORM);
    if (p->loc_sampler >= 0) {
        static const GLint units[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        glUniform1iv(p->loc_sampler, 8, units);
    }
}
static Program *program_new(GLuint id, int from_arb) {
    Program *p = program_of(id);
    if (p) return p;
    if (nprograms == PROGRAMS) { LOGE("too many programs"); return 0; }
    p = &programs[nprograms++];
    memset(p, 0, sizeof *p);
    p->id = id;
    p->from_arb = from_arb;
    return p;
}

/* ---- shader translation ---- */
static GLuint c_glCreateShader(GLenum type) {
    GLuint id = glCreateShader(type);
    if (nshaders < SHADERS) {
        Shader *s = &shaders[nshaders++];
        memset(s, 0, sizeof *s);
        s->id = id;
        s->stage = type == GL_FRAGMENT_SHADER ? GLSL_STAGE_FRAGMENT : GLSL_STAGE_VERTEX;
    } else {
        LOGE("too many shaders (%d)", nshaders);
    }
    return id;
}
static void c_glShaderSource(GLuint shader, GLsizei count, const GLchar *const *strings, const GLint *lengths) {
    Shader *s = shader_of(shader);
    if (!s) { glShaderSource(shader, count, strings, lengths); return; }
    size_t total = 0;
    for (GLsizei i = 0; i < count; i++)
        total += lengths && lengths[i] >= 0 ? (size_t)lengths[i] : strlen(strings[i]);
    char *raw = malloc(total + 1);
    if (!raw) return;
    size_t at = 0;
    for (GLsizei i = 0; i < count; i++) {
        size_t n = lengths && lengths[i] >= 0 ? (size_t)lengths[i] : strlen(strings[i]);
        memcpy(raw + at, strings[i], n);
        at += n;
    }
    raw[at] = 0;
    free(s->source);
    GlslResult r;
    const char *what = s->stage == GLSL_STAGE_FRAGMENT ? "fragment shader" : "vertex shader";
    s->source = glsl120_to_es300(s->stage, raw, what, &r);
    if (!s->source) {
        shaders_failed++;
        LOGE("%s cannot run on GLES: %s", what, r.error);
        LOGW("the source as the game wrote it:\n%s", raw);
        static const char *empty = "#version 300 es\nprecision highp float;\nvoid main(void) {}\n";
        s->source = strdup(empty);
    } else if (r.warnings) {
        LOGI("%s translated: %s", what, r.notes);
    }
    free(raw);
    const GLchar *text = s->source;
    glShaderSource(shader, 1, &text, 0);
}
static void c_glCompileShader(GLuint shader) {
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return;
    static char log[4096];
    GLsizei n = 0;
    glGetShaderInfoLog(shader, sizeof log, &n, log);
    Shader *s = shader_of(shader);
    LOGE("shader %u did not compile: %s", shader, log);
    if (s && s->source) LOGW("the translated source:\n%s", s->source);
    shaders_failed++;
}
static void c_glDeleteShader(GLuint shader) {
    Shader *s = shader_of(shader);
    if (s) { free(s->source); s->source = 0; }
    glDeleteShader(shader);
}

/* ---- the ARB program family ---- */
static GLuint arb_compile(ArbProgram *a, const char *source) {
    ArbParams params;
    char *text = arb_program_to_glsl_es(a->stage, source, a->stage == ARB_FRAGMENT ? "fragment program" : "vertex program",
                                        &a->r, &params);
    if (!text) {
        LOGE("ARB program cannot run on GLES: %s", a->r.error);
        LOGW("the program as the game wrote it:\n%s", source);
        return 0;
    }
    GLuint shader = glCreateShader(a->stage == ARB_FRAGMENT ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    const GLchar *src = text;
    glShaderSource(shader, 1, &src, 0);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        static char log[4096];
        GLsizei n = 0;
        glGetShaderInfoLog(shader, sizeof log, &n, log);
        LOGE("the translated ARB program did not compile: %s", log);
        LOGW("the translation:\n%s", text);
        free(text);
        glDeleteShader(shader);
        return 0;
    }
    free(text);
    GLuint program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        static char log[4096];
        GLsizei n = 0;
        glGetProgramInfoLog(program, sizeof log, &n, log);
        LOGE("the translated ARB program did not link: %s", log);
        glDeleteProgram(program);
        return 0;
    }
    Program *p = program_new(program, 1);
    if (p) program_locations(p);
    LOGI("%s program translated: %d instructions", a->stage == ARB_FRAGMENT ? "fragment" : "vertex", a->r.instructions);
    return program;
}
static void c_glGenProgramsARB(GLsizei n, GLuint *ids) {
    for (GLsizei i = 0; i < n; i++) {
        if (narbs == ARBS) { ids[i] = 0; continue; }
        ArbProgram *a = &arbs[narbs++];
        memset(a, 0, sizeof *a);
        /* the names the game sees must not be GLSL program names: keep them apart */
        a->id = 0x40000000u + (GLuint)narbs;
        ids[i] = a->id;
    }
}
static void c_glDeleteProgramsARB(GLsizei n, const GLuint *ids) {
    for (GLsizei i = 0; i < n; i++) {
        ArbProgram *a = arb_of(ids[i]);
        if (!a) continue;
        if (a->gl) glDeleteProgram(a->gl);
        a->id = a->gl = 0;
    }
}
static void c_glBindProgramARB(GLenum target, GLuint id) {
    int stage = target == GL_FRAGMENT_PROGRAM_ARB ? ARB_FRAGMENT : ARB_VERTEX;
    ArbProgram *a = arb_of(id);
    arb_bound[stage] = a;
    if (!a || !a->gl) return;
    glUseProgram(a->gl);
    current = program_of(a->gl);
    if (current) push_all();
}
static void c_glProgramStringARB(GLenum target, GLenum format, GLsizei len, const void *string) {
    if (format != GL_PROGRAM_FORMAT_ASCII_ARB) { cannot("glProgramStringARB with a format that is not ASCII"); return; }
    int stage = target == GL_FRAGMENT_PROGRAM_ARB ? ARB_FRAGMENT : ARB_VERTEX;
    ArbProgram *a = arb_bound[stage];
    if (!a) { cannot("glProgramStringARB without glBindProgramARB"); return; }
    if (a->gl) { glDeleteProgram(a->gl); a->gl = 0; }
    char *source = malloc((size_t)len + 1);
    if (!source) return;
    memcpy(source, string, (size_t)len);
    source[len] = 0;
    a->gl = arb_compile(a, source);
    free(source);
    a->linked = a->gl != 0;
}
static void c_glProgramLocalParameter4fvARB(GLenum target, GLuint index, const GLfloat *values) {
    ArbProgram *a = arb_bound[target == GL_FRAGMENT_PROGRAM_ARB ? ARB_FRAGMENT : ARB_VERTEX];
    if (!a || index > 31) { cannot("glProgramLocalParameter outside a bound program"); return; }
    memcpy(a->local[index], values, 4 * sizeof(float));
    if (current && current->id == a->gl) push_arb(current);
}
static void c_glProgramEnvParameter4fvARB(GLenum target, GLuint index, const GLfloat *values) {
    ArbProgram *a = arb_bound[target == GL_FRAGMENT_PROGRAM_ARB ? ARB_FRAGMENT : ARB_VERTEX];
    if (!a || index > 31) { cannot("glProgramEnvParameter outside a bound program"); return; }
    memcpy(a->env[index], values, 4 * sizeof(float));
    if (current && current->id == a->gl) push_arb(current);
}
static void c_glProgramLocalParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    GLfloat v[4] = {x, y, z, w};
    c_glProgramLocalParameter4fvARB(target, index, v);
}
static void c_glProgramEnvParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    GLfloat v[4] = {x, y, z, w};
    c_glProgramEnvParameter4fvARB(target, index, v);
}
static void c_glGetProgramivARB(GLenum target, GLenum pname, GLint *value) {
    int stage = target == GL_FRAGMENT_PROGRAM_ARB ? ARB_FRAGMENT : ARB_VERTEX;
    ArbProgram *a = arb_bound[stage];
    if (!value) return;
    if (pname == GL_PROGRAM_ERROR_POSITION_ARB) { *value = -1; return; }
    if (pname == GL_PROGRAM_BINDING_ARB) { *value = a ? (GLint)a->id : 0; return; }
    *value = a && a->linked ? 1 : 0;
}
static GLboolean c_glIsProgramARB(GLuint id) { return arb_of(id) != 0; }
static void c_glGetProgramStringARB(GLenum target, GLenum pname, void *string) {
    (void)target; (void)pname; (void)string;
    cannot("glGetProgramStringARB");
}

/* ---- linking and switching programs ---- */
static void c_glLinkProgram(GLuint program) {
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        static char log[4096];
        GLsizei n = 0;
        glGetProgramInfoLog(program, sizeof log, &n, log);
        LOGE("program %u did not link: %s", program, log);
        return;
    }
    Program *p = program_new(program, 0);
    if (!p) return;
    unsigned long long hash = 0;
    for (int i = 0; i < nshaders; i++)
        if (shaders[i].source) hash ^= fnv(shaders[i].source, strlen(shaders[i].source));
    if (hash && cache_load(program, hash)) {
        /* the driver took its own binary: no locations to look up, the uniforms are
           the same ones (same source, same driver) and are pushed by name again */
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (linked) {
            program_locations(p);
            return;
        }
    }
    program_locations(p);
    cache_store(program, hash);
}
static void c_glUseProgram(GLuint program) {
    glUseProgram(program);
    current = program ? program_of(program) : 0;
    if (current) push_all();
}
static void c_glDeleteProgram(GLuint program) {
    Program *p = program_of(program);
    if (p) {
        p->id = 0;
        if (current == p) current = 0;
    }
    glDeleteProgram(program);
}

/* ---- state ---- */
static void c_glAlphaFunc(GLenum func, GLclampf ref) {
    alpha_func = func;
    alpha_ref = ref;
    state_changed();
}
static void c_glEnable(GLenum cap) {
    if (cap == GL_ALPHA_TEST) { alpha_test_on = 1; state_changed(); return; }
    if (cap == GL_VERTEX_PROGRAM_ARB || cap == GL_FRAGMENT_PROGRAM_ARB) return; /* always on here */
    glEnable(cap);
}
static void c_glDisable(GLenum cap) {
    if (cap == GL_ALPHA_TEST) { alpha_test_on = 0; state_changed(); return; }
    if (cap == GL_VERTEX_PROGRAM_ARB || cap == GL_FRAGMENT_PROGRAM_ARB) return;
    glDisable(cap);
}
static GLboolean c_glIsEnabled(GLenum cap) {
    if (cap == GL_ALPHA_TEST) return alpha_test_on ? GL_TRUE : GL_FALSE;
    if (cap == GL_VERTEX_PROGRAM_ARB || cap == GL_FRAGMENT_PROGRAM_ARB) return GL_TRUE;
    return glIsEnabled(cap);
}

/* ---- the matrix state ---- */
static void c_glMatrixMode(GLenum mode) {
    matrix_mode = mode == GL_PROJECTION ? M_PROJECTION : mode == GL_TEXTURE ? M_TEXTURE : M_MODELVIEW;
}
static void c_glLoadIdentity(void) { identity(matrix[matrix_mode][matrix_top[matrix_mode] - 1]); state_changed(); }
static void c_glLoadMatrixf(const GLfloat *m) {
    memcpy(matrix[matrix_mode][matrix_top[matrix_mode] - 1], m, 16 * sizeof(float));
    state_changed();
}
static void c_glLoadMatrixd(const GLdouble *m) {
    float f[16];
    for (int i = 0; i < 16; i++) f[i] = (float)m[i];
    c_glLoadMatrixf(f);
}
static void c_glMultMatrixf(const GLfloat *m) {
    float *dest = matrix[matrix_mode][matrix_top[matrix_mode] - 1];
    mul4(dest, dest, m);
    state_changed();
}
static void c_glMultMatrixd(const GLdouble *m) {
    float f[16];
    for (int i = 0; i < 16; i++) f[i] = (float)m[i];
    c_glMultMatrixf(f);
}
static void c_glPushMatrix(void) {
    if (matrix_top[matrix_mode] == 4) { cannot("a matrix stack deeper than 4"); return; }
    memcpy(matrix[matrix_mode][matrix_top[matrix_mode]], matrix[matrix_mode][matrix_top[matrix_mode] - 1],
           16 * sizeof(float));
    matrix_top[matrix_mode]++;
    state_changed();
}
static void c_glPopMatrix(void) {
    if (matrix_top[matrix_mode] > 1) matrix_top[matrix_mode]--;
    state_changed();
}

/* ---- textures ---- */
static struct { GLenum internal, format, type; } seen_formats[32];
static int nseen;
static int new_format(GLenum internal, GLenum format, GLenum type) {
    for (int i = 0; i < nseen; i++)
        if (seen_formats[i].internal == internal && seen_formats[i].format == format && seen_formats[i].type == type)
            return 0;
    if (nseen < 32) {
        seen_formats[nseen].internal = internal;
        seen_formats[nseen].format = format;
        seen_formats[nseen].type = type;
        nseen++;
    }
    return 1;
}
static void upload(GLenum target, GLint level, const TexPlan *plan, GLsizei w, GLsizei h, GLint border,
                   const void *pixels) {
    if (plan->verdict == TEX_TRANSCODE && pixels) {
        unsigned char *rgba = malloc((size_t)w * h * 4);
        if (!rgba) return;
        if (dxt_decode(plan->dxt, pixels, (unsigned)w, (unsigned)h, rgba) == 0)
            glTexImage2D(target, level, GL_RGBA8, w, h, border, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
        return;
    }
    if (plan->verdict == TEX_SWIZZLE && pixels) {
        unsigned char *rgba = malloc((size_t)w * h * 4);
        if (!rgba) return;
        bgra_to_rgba(rgba, pixels, (unsigned)w * (unsigned)h);
        glTexImage2D(target, level, GL_RGBA8, w, h, border, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);
        return;
    }
    if (plan->verdict == TEX_UNSUPPORTED) { cannot("this texture format"); return; }
    glTexImage2D(target, level, (GLint)plan->internal, w, h, border, plan->format, plan->type, pixels);
}
static void c_glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border,
                           GLenum format, GLenum type, const void *pixels) {
    TexPlan plan = tex_plan((unsigned)internal, format, type, 0);
    if (new_format((GLenum)internal, format, type)) LOGI("texture %dx%d %x/%x/%x: %s", w, h, internal, format, type, plan.why);
    upload(target, level, &plan, w, h, border, pixels);
}
static void c_glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                              GLenum type, const void *pixels) {
    if (format == 0x80E1 /* GL_BGRA */) { /* EXT_texture_format_BGRA8888, which essentially every driver has */
        glTexSubImage2D(target, level, x, y, w, h, 0x80E1, type, pixels);
        return;
    }
    glTexSubImage2D(target, level, x, y, w, h, format, type, pixels);
}
static void c_glCompressedTexImage2D(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h, GLint border,
                                     GLsizei size, const void *data) {
    TexPlan plan = tex_plan(internal, 0, 0, (unsigned)size);
    if (plan.verdict != TEX_TRANSCODE) { cannot("a compressed texture that is not S3TC"); return; }
    if (new_format(internal, 0, 0)) LOGI("compressed texture %x: %s", internal, plan.why);
    upload(target, level, &plan, w, h, border, data);
}
static void c_glTexImage1D(GLenum target, GLint level, GLint internal, GLsizei w, GLint border, GLenum format,
                           GLenum type, const void *pixels) {
    (void)target; (void)level; (void)internal; (void)w; (void)border; (void)format; (void)type; (void)pixels;
    cannot("1D textures");
}
static void c_glGetTexImage(GLenum target, GLint level, GLenum format, GLenum type, void *pixels) {
    (void)target; (void)level; (void)format; (void)type;
    if (pixels) memset(pixels, 0, 4);
    cannot("glGetTexImage");
}

/* ---- buffers: the two desktop calls ES 3.00 does not have ---- */
static void *c_glMapBuffer(GLenum target, GLenum access) {
    GLint size = 0;
    glGetBufferParameteriv(target, GL_BUFFER_SIZE, &size);
    if (size <= 0) return 0;
    GLbitfield bits = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT;
    if (access == GL_READ_ONLY) bits = GL_MAP_READ_BIT;
    if (access == GL_WRITE_ONLY) bits = GL_MAP_WRITE_BIT;
    return glMapBufferRange(target, 0, size, bits);
}
static GLboolean c_glUnmapBuffer(GLenum target) { return glUnmapBuffer(target); }
static void c_glGetBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, void *data) {
    unsigned char *p = glMapBufferRange(target, offset, size, GL_MAP_READ_BIT);
    if (!p) return;
    memcpy(data, p, (size_t)size);
    glUnmapBuffer(target);
}

/* ---- attributes spelled the ARB way ---- */
static void c_glVertexAttribPointerARB(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,
                                       const void *pointer) {
    glVertexAttribPointer(index, size, type, normalized, stride, pointer);
}
static void c_glEnableVertexAttribArrayARB(GLuint index) { glEnableVertexAttribArray(index); }
static void c_glDisableVertexAttribArrayARB(GLuint index) { glDisableVertexAttribArray(index); }

/* ---- extensions: only what this layer really provides ---- */
static const char *extension_string(void) {
    static char text[8192];
    if (text[0]) return text;
    static const char *const list[] = {
        "GL_ARB_multitexture", "GL_ARB_texture_env_add", "GL_ARB_texture_env_combine",
        "GL_ARB_texture_env_dot3", "GL_ARB_texture_cube_map", "GL_ARB_texture_non_power_of_two",
        "GL_ARB_texture_compression", "GL_EXT_texture_compression_s3tc", "GL_ARB_vertex_buffer_object",
        "GL_ARB_pixel_buffer_object", "GL_ARB_framebuffer_object", "GL_ARB_depth_texture",
        "GL_ARB_shader_objects", "GL_ARB_vertex_shader", "GL_ARB_fragment_shader",
        "GL_ARB_shading_language_100", "GL_ARB_vertex_program", "GL_ARB_fragment_program",
        "GL_ARB_map_buffer_range",
    };
    size_t at = 0;
    for (size_t i = 0; i < sizeof list / sizeof *list; i++) {
        int n = snprintf(text + at, sizeof text - at, "%s ", list[i]);
        if (n < 0 || (size_t)n >= sizeof text - at) break;
        at += (size_t)n;
    }
    const char *own = (const char *)glGetString(GL_EXTENSIONS);
    if (own) {
        size_t n = strlen(own);
        if (at + n + 2 < sizeof text) {
            memcpy(text + at, own, n);
            at += n;
            text[at++] = ' ';
            text[at] = 0;
        }
    }
    return text;
}
static const GLubyte *c_glGetString(GLenum name) {
    static char version[96];
    if (name == GL_EXTENSIONS) return (const GLubyte *)extension_string();
    if (name == GL_VERSION) {
        const char *own = (const char *)glGetString(name);
        /* the game parses this to decide what it may use; the extensions above are
           what matter, and they are all backed by this file */
        snprintf(version, sizeof version, "2.1 %s", own ? own : "");
        return (const GLubyte *)version;
    }
    return (const GLubyte *)glGetString(name);
}
static void c_glGetIntegerv(GLenum pname, GLint *value) {
    switch (pname) {
    case 0x84E2: *value = 8; return;  /* GL_MAX_TEXTURE_UNITS */
    case 0x8871: *value = 8; return;  /* GL_MAX_TEXTURE_COORDS */
    case 0x8869: *value = 16; return; /* GL_MAX_VERTEX_ATTRIBS */
    default: break;
    }
    glGetIntegerv(pname, value);
}

/* ---- things that are simply not there ---- */
static void c_glPolygonMode(GLenum face, GLenum mode) {
    (void)face;
    if (mode != GL_FILL) cannot("glPolygonMode (wireframe)");
}
static void c_glDrawBuffer(GLenum mode) { (void)mode; }
static void c_glReadBuffer(GLenum mode) { (void)mode; }
static void c_glPointSize(GLfloat size) { (void)size; }
static void c_glLineWidth(GLfloat width) {
    if (width != 1.0f) cannot("lines wider than 1 (GLES 3.00 allows 1 only)");
    glLineWidth(1.0f);
}
static void c_glShadeModel(GLenum mode) { (void)mode; }
static void c_glColorMaterial(GLenum face, GLenum mode) { (void)face; (void)mode; }
static void c_glLightfv(GLenum l, GLenum p, const GLfloat *v) { (void)l; (void)p; (void)v; cannot("fixed function lighting"); }
static void c_glLightf(GLenum l, GLenum p, GLfloat v) { (void)l; (void)p; (void)v; cannot("fixed function lighting"); }
static void c_glLightModelfv(GLenum p, const GLfloat *v) { (void)p; (void)v; cannot("fixed function lighting"); }
static void c_glLightModelf(GLenum p, GLfloat v) { (void)p; (void)v; cannot("fixed function lighting"); }
static void c_glMaterialfv(GLenum f, GLenum p, const GLfloat *v) { (void)f; (void)p; (void)v; cannot("fixed function materials"); }
static void c_glMaterialf(GLenum f, GLenum p, GLfloat v) { (void)f; (void)p; (void)v; cannot("fixed function materials"); }
static void c_glTexEnvi(GLenum t, GLenum p, GLint v) { (void)t; (void)p; (void)v; cannot("fixed function texture environment"); }
static void c_glTexEnvf(GLenum t, GLenum p, GLfloat v) { (void)t; (void)p; (void)v; cannot("fixed function texture environment"); }
static void c_glTexEnvfv(GLenum t, GLenum p, const GLfloat *v) { (void)t; (void)p; (void)v; cannot("fixed function texture environment"); }
static void c_glFogfv(GLenum p, const GLfloat *v) { (void)p; (void)v; cannot("fixed function fog"); }
static void c_glFogf(GLenum p, GLfloat v) { (void)p; (void)v; cannot("fixed function fog"); }
static void c_glFogi(GLenum p, GLint v) { (void)p; (void)v; cannot("fixed function fog"); }
static void c_glClipPlane(GLenum p, const GLdouble *e) { (void)p; (void)e; cannot("user clip planes"); }
static void c_glClientActiveTexture(GLenum u) { (void)u; }
static void c_glEnableClientState(GLenum cap) { (void)cap; cannot("client side vertex arrays"); }
static void c_glDisableClientState(GLenum cap) { (void)cap; }
static void c_glVertexPointer(GLint a, GLenum b, GLsizei c, const void *d) { (void)a; (void)b; (void)c; (void)d; cannot("client side vertex arrays"); }
static void c_glNormalPointer(GLenum a, GLsizei b, const void *c) { (void)a; (void)b; (void)c; cannot("client side vertex arrays"); }
static void c_glTexCoordPointer(GLint a, GLenum b, GLsizei c, const void *d) { (void)a; (void)b; (void)c; (void)d; cannot("client side vertex arrays"); }
static void c_glColorPointer(GLint a, GLenum b, GLsizei c, const void *d) { (void)a; (void)b; (void)c; (void)d; cannot("client side vertex arrays"); }
static void c_glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { (void)r; (void)g; (void)b; (void)a; }
static void c_glClearDepth(GLclampd depth) { glClearDepthf((GLclampf)depth); }
static void c_glDepthRange(GLclampd near, GLclampd far) { glDepthRangef((GLclampf)near, (GLclampf)far); }

/* ---- draws ES spells differently, or lacks ---- */
typedef void (*DrawRangeElementsBaseVertex)(GLenum, GLuint, GLuint, GLsizei, GLenum, const void *, GLint);
typedef void (*DrawElementsBaseVertex)(GLenum, GLsizei, GLenum, const void *, GLint);
static void *pick(const char *const *names) {
    for (int i = 0; names[i]; i++) {
        void *p = (void *)eglGetProcAddress(names[i]);
        if (p) return p;
    }
    return 0;
}
static void c_glDrawRangeElementsBaseVertex(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type,
                                            const void *indices, GLint basevertex) {
    static DrawRangeElementsBaseVertex fn;
    static int looked;
    if (!looked) {
        looked = 1;
        fn = (DrawRangeElementsBaseVertex)pick((const char *const[]){
            "glDrawRangeElementsBaseVertex", "glDrawRangeElementsBaseVertexOES", "glDrawRangeElementsBaseVertexEXT", 0});
    }
    if (fn) { fn(mode, start, end, count, type, indices, basevertex); return; }
    cannot("glDrawRangeElementsBaseVertex: drawn without the base vertex");
    glDrawRangeElements(mode, start, end, count, type, indices);
}
static void c_glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type, const void *indices, GLint basevertex) {
    static DrawElementsBaseVertex fn;
    static int looked;
    if (!looked) {
        looked = 1;
        fn = (DrawElementsBaseVertex)pick((const char *const[]){
            "glDrawElementsBaseVertex", "glDrawElementsBaseVertexOES", "glDrawElementsBaseVertexEXT", 0});
    }
    if (fn) { fn(mode, count, type, indices, basevertex); return; }
    cannot("glDrawElementsBaseVertex: drawn without the base vertex");
    glDrawElements(mode, count, type, indices);
}
static void c_glDrawElementsInstancedARB(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei n) {
    glDrawElementsInstanced(mode, count, type, indices, n);
}
static void c_glDrawArraysInstancedARB(GLenum mode, GLint first, GLsizei count, GLsizei n) {
    glDrawArraysInstanced(mode, first, count, n);
}
static void c_glMultiDrawElements(GLenum mode, const GLsizei *counts, GLenum type, const void *const *indices, GLsizei n) {
    for (GLsizei i = 0; i < n; i++)
        if (counts[i] > 0) glDrawElements(mode, counts[i], type, indices[i]);
}

/* ---- the table ---- */
typedef struct { const char *name; void *fn; } Entry;
static const Entry table[] = {
    {"glCreateShader", (void *)c_glCreateShader},
    {"glCreateShaderObjectARB", (void *)c_glCreateShader},
    {"glShaderSource", (void *)c_glShaderSource},
    {"glShaderSourceARB", (void *)c_glShaderSource},
    {"glCompileShader", (void *)c_glCompileShader},
    {"glCompileShaderARB", (void *)c_glCompileShader},
    {"glDeleteShader", (void *)c_glDeleteShader},
    {"glLinkProgram", (void *)c_glLinkProgram},
    {"glLinkProgramARB", (void *)c_glLinkProgram},
    {"glUseProgram", (void *)c_glUseProgram},
    {"glUseProgramObjectARB", (void *)c_glUseProgram},
    {"glDeleteProgram", (void *)c_glDeleteProgram},

    {"glGenProgramsARB", (void *)c_glGenProgramsARB},
    {"glGenProgramsNV", (void *)c_glGenProgramsARB},
    {"glDeleteProgramsARB", (void *)c_glDeleteProgramsARB},
    {"glBindProgramARB", (void *)c_glBindProgramARB},
    {"glBindProgramNV", (void *)c_glBindProgramARB},
    {"glProgramStringARB", (void *)c_glProgramStringARB},
    {"glProgramLocalParameter4fvARB", (void *)c_glProgramLocalParameter4fvARB},
    {"glProgramLocalParameter4fARB", (void *)c_glProgramLocalParameter4fARB},
    {"glProgramEnvParameter4fvARB", (void *)c_glProgramEnvParameter4fvARB},
    {"glProgramEnvParameter4fARB", (void *)c_glProgramEnvParameter4fARB},
    {"glGetProgramivARB", (void *)c_glGetProgramivARB},
    {"glGetProgramStringARB", (void *)c_glGetProgramStringARB},
    {"glIsProgramARB", (void *)c_glIsProgramARB},

    {"glAlphaFunc", (void *)c_glAlphaFunc},
    {"glEnable", (void *)c_glEnable},
    {"glDisable", (void *)c_glDisable},
    {"glIsEnabled", (void *)c_glIsEnabled},

    {"glMatrixMode", (void *)c_glMatrixMode},
    {"glLoadIdentity", (void *)c_glLoadIdentity},
    {"glLoadMatrixf", (void *)c_glLoadMatrixf},
    {"glLoadMatrixd", (void *)c_glLoadMatrixd},
    {"glMultMatrixf", (void *)c_glMultMatrixf},
    {"glMultMatrixd", (void *)c_glMultMatrixd},
    {"glPushMatrix", (void *)c_glPushMatrix},
    {"glPopMatrix", (void *)c_glPopMatrix},

    {"glTexImage2D", (void *)c_glTexImage2D},
    {"glTexSubImage2D", (void *)c_glTexSubImage2D},
    {"glTexImage1D", (void *)c_glTexImage1D},
    {"glCompressedTexImage2D", (void *)c_glCompressedTexImage2D},
    {"glCompressedTexImage2DARB", (void *)c_glCompressedTexImage2D},
    {"glGetTexImage", (void *)c_glGetTexImage},

    {"glMapBuffer", (void *)c_glMapBuffer},
    {"glMapBufferARB", (void *)c_glMapBuffer},
    {"glUnmapBufferARB", (void *)c_glUnmapBuffer},
    {"glGetBufferSubData", (void *)c_glGetBufferSubData},

    {"glVertexAttribPointerARB", (void *)c_glVertexAttribPointerARB},
    {"glEnableVertexAttribArrayARB", (void *)c_glEnableVertexAttribArrayARB},
    {"glDisableVertexAttribArrayARB", (void *)c_glDisableVertexAttribArrayARB},

    {"glGetString", (void *)c_glGetString},
    {"glGetIntegerv", (void *)c_glGetIntegerv},

    {"glPolygonMode", (void *)c_glPolygonMode},
    {"glDrawBuffer", (void *)c_glDrawBuffer},
    {"glReadBuffer", (void *)c_glReadBuffer},
    {"glPointSize", (void *)c_glPointSize},
    {"glLineWidth", (void *)c_glLineWidth},
    {"glShadeModel", (void *)c_glShadeModel},
    {"glColorMaterial", (void *)c_glColorMaterial},
    {"glLightfv", (void *)c_glLightfv},
    {"glLightf", (void *)c_glLightf},
    {"glLightModelfv", (void *)c_glLightModelfv},
    {"glLightModelf", (void *)c_glLightModelf},
    {"glMaterialfv", (void *)c_glMaterialfv},
    {"glMaterialf", (void *)c_glMaterialf},
    {"glTexEnvi", (void *)c_glTexEnvi},
    {"glTexEnvf", (void *)c_glTexEnvf},
    {"glTexEnvfv", (void *)c_glTexEnvfv},
    {"glFogfv", (void *)c_glFogfv},
    {"glFogf", (void *)c_glFogf},
    {"glFogi", (void *)c_glFogi},
    {"glClipPlane", (void *)c_glClipPlane},
    {"glClientActiveTexture", (void *)c_glClientActiveTexture},
    {"glEnableClientState", (void *)c_glEnableClientState},
    {"glDisableClientState", (void *)c_glDisableClientState},
    {"glVertexPointer", (void *)c_glVertexPointer},
    {"glNormalPointer", (void *)c_glNormalPointer},
    {"glTexCoordPointer", (void *)c_glTexCoordPointer},
    {"glColorPointer", (void *)c_glColorPointer},
    {"glColor4f", (void *)c_glColor4f},
    {"glClearDepth", (void *)c_glClearDepth},
    {"glDepthRange", (void *)c_glDepthRange},

    {"glDrawRangeElementsBaseVertex", (void *)c_glDrawRangeElementsBaseVertex},
    {"glDrawElementsBaseVertex", (void *)c_glDrawElementsBaseVertex},
    {"glDrawElementsInstancedARB", (void *)c_glDrawElementsInstancedARB},
    {"glDrawArraysInstancedARB", (void *)c_glDrawArraysInstancedARB},
    {"glMultiDrawElements", (void *)c_glMultiDrawElements},
};

void *gl_compat_address(const char *name) {
    for (size_t i = 0; i < sizeof table / sizeof *table; i++)
        if (!strcmp(table[i].name, name)) return table[i].fn;
    return 0;
}
void gl_compat_new_context(void) {
    pthread_mutex_lock(&report_lock);
    for (int i = 0; i < nshaders; i++) { free(shaders[i].source); shaders[i].source = 0; }
    nshaders = 0;
    nprograms = 0;
    current = 0;
    for (int i = 0; i < narbs; i++) { arbs[i].gl = 0; arbs[i].linked = 0; }
    arb_bound[0] = arb_bound[1] = 0;
    reset_matrices();
    alpha_test_on = 0;
    alpha_func = GL_ALWAYS;
    alpha_ref = 0;
    pthread_mutex_unlock(&report_lock);
}
