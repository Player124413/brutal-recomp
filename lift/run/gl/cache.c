/* Calls of the game which change nothing are not passed on. The game sets its whole state before every draw call
   (about 27 GL calls per draw); most of them repeat what is set already, and each one costs time in the driver.

   What a thread has set is remembered per thread and forgotten when it makes a context current. Parameters of
   textures and values of uniforms belong to objects which contexts share: they are remembered per object.
   Whatever could change remembered state behind this file's back (deleting objects, linking, the rarer ways to bind)
   calls gl_cache_reset(), which makes every thread forget everything: see RESET in gen_gl.py.

   GLCACHE=0 passes everything on. GLCACHE=check asks the driver before a call is left out and reports when the
   driver's state is not what was remembered (slow, for testing). */
#include <string.h>
#include "real.h"

int gl_cache = 1, gl_checking;
#define checking gl_checking
static unsigned epoch = 1; /* raised by gl_cache_reset */
static unsigned long long resets, mismatches;

enum { UNITS = 32, TARGETS = 3, ATTRIBS = 32, TEXTURES = 1 << 15, PROGRAMS = 1 << 13, LOCATIONS = 128, PARAMS = 8 };
typedef struct {
    unsigned epoch;
    GLenum unit;                    /* 0: not known */
    GLuint texture[UNITS][TARGETS]; /* ~0: not known */
    GLuint program, array_buffer, element_buffer, vertex_array; /* ~0: not known */
    u32 enabled, enabled_known;     /* a bit per vertex attribute */
    struct { int known; GLint size; GLenum type; GLboolean normalized; GLsizei stride; const void *pointer; GLuint buffer; } pointer[ATTRIBS];
    GLuint divisor[ATTRIBS];        /* ~0: not known */
} Thread;
static __thread Thread mine;

/* per texture: the parameters set with glTexParameteri */
static struct { unsigned epoch, n; struct { GLenum name; GLint value; } p[PARAMS]; } textures[TEXTURES];
/* per program: the values of single uniforms set with glUniform1i and glUniform4fv */
typedef struct { unsigned epoch; int kind; union { GLint i; GLfloat f[4]; } v; } Uniform;
static Uniform *programs[PROGRAMS];

void gl_cache_setup(void) {
    const char *s = getenv("GLCACHE");
    gl_cache = !s || strcmp(s, "0");
    checking = s && !strcmp(s, "check");
    gl_who = getenv("GLWHO") != 0;
}
void gl_cache_reset(void) { __atomic_add_fetch(&epoch, 1, __ATOMIC_RELAXED); resets++; }
static void forget_arrays(Thread *t) {
    t->element_buffer = ~0u;
    t->enabled_known = 0;
    for (int i = 0; i < ATTRIBS; i++) { t->pointer[i].known = 0; t->divisor[i] = ~0u; }
}
static void forget(Thread *t) {
    t->unit = 0;
    memset(t->texture, 0xff, sizeof t->texture);
    t->program = t->array_buffer = t->vertex_array = ~0u;
    forget_arrays(t);
}
/* a thread made a context current: it knows nothing about that context */
void gl_cache_new_context(void) { mine.epoch = 0; }
static Thread *thread(void) {
    Thread *t = &mine;
    unsigned now = __atomic_load_n(&epoch, __ATOMIC_RELAXED);
    if (t->epoch != now) { forget(t); t->epoch = now; }
    return t;
}
void gl_who_report(void);
void gl_cache_report(void) {
    gl_who_report();
    fprintf(stderr, "gl cache: %llu resets%s\n", resets, gl_cache ? "" : " (off)");
    if (checking) fprintf(stderr, "gl cache: checked, %llu mismatches\n", mismatches);
    resets = 0;
}

/* GLCACHE=check */
#define HOST(name, ...) ({ static __typeof__(&name) h_; if (!h_) h_ = (__typeof__(&name))gl_address(#name); h_(__VA_ARGS__); })
static int wrong(const char *what, long long expected, long long found) {
    if (expected == found) return 0;
    if (mismatches++ < 40) fprintf(stderr, "gl cache: %s remembered as %lld, the driver says %lld\n", what, expected, found);
    return 1;
}
static GLint integer(GLenum name) { GLint v = 0; HOST(glGetIntegerv, name, &v); return v; }
static GLint attribute(GLuint index, GLenum name) { GLint v = 0; HOST(glGetVertexAttribiv, index, name, &v); return v; }
#define CHECK(what, expected, found) (checking && wrong(what, (long long)(expected), (long long)(found)))

static int target_index(GLenum target) {
    return target == GL_TEXTURE_2D ? 0 : target == GL_TEXTURE_CUBE_MAP ? 1 : target == GL_TEXTURE_3D ? 2 : -1;
}
static GLenum binding_of(GLenum target) {
    return target == GL_TEXTURE_2D ? GL_TEXTURE_BINDING_2D : target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_BINDING_CUBE_MAP
         : GL_TEXTURE_BINDING_3D;
}

/* The filters have the arguments of the GL function and return 1 when the call can be left out. */
int gl_skip_glActiveTexture(GLenum unit) {
    Thread *t = thread();
    if (t->unit == unit) return !CHECK("active texture", unit, integer(GL_ACTIVE_TEXTURE));
    t->unit = unit;
    return 0;
}
int gl_skip_glBindTexture(GLenum target, GLuint texture) {
    Thread *t = thread();
    int k = target_index(target);
    u32 unit = t->unit - GL_TEXTURE0;
    if (k < 0 || !t->unit || unit >= UNITS) return 0;
    if (t->texture[unit][k] == texture) return !CHECK("bound texture", texture, integer(binding_of(target)));
    t->texture[unit][k] = texture;
    return 0;
}
int gl_skip_glTexParameteri(GLenum target, GLenum name, GLint value) {
    Thread *t = thread();
    int k = target_index(target);
    u32 unit = t->unit - GL_TEXTURE0;
    if (k < 0 || !t->unit || unit >= UNITS) return 0;
    GLuint id = t->texture[unit][k];
    if (!id || id >= TEXTURES) return 0; /* not known (~0), the default texture, or too many */
    __typeof__(&textures[0]) x = &textures[id];
    if (x->epoch != t->epoch) { x->epoch = t->epoch; x->n = 0; }
    for (unsigned i = 0; i < x->n; i++) {
        if (x->p[i].name != name) continue;
        if (x->p[i].value == value) {
            if (!checking) return 1;
            GLint found = 0;
            HOST(glGetTexParameteriv, target, name, &found);
            return !wrong("texture parameter", value, found);
        }
        x->p[i].value = value;
        return 0;
    }
    if (x->n < PARAMS) { x->p[x->n].name = name; x->p[x->n++].value = value; }
    return 0;
}
int gl_skip_glUseProgram(GLuint program) {
    Thread *t = thread();
    if (t->program == program) return !CHECK("program", program, integer(GL_CURRENT_PROGRAM));
    t->program = program;
    return 0;
}
static Uniform *uniform(Thread *t, GLint location) {
    if (t->program == ~0u || !t->program || t->program >= PROGRAMS || location < 0 || location >= LOCATIONS) return 0;
    Uniform *p = __atomic_load_n(&programs[t->program], __ATOMIC_ACQUIRE);
    if (!p) {
        p = calloc(LOCATIONS, sizeof *p);
        Uniform *other = 0;
        if (!__atomic_compare_exchange_n(&programs[t->program], &other, p, 0, __ATOMIC_RELEASE, __ATOMIC_ACQUIRE)) {
            free(p);
            p = other;
        }
    }
    Uniform *u = &p[location];
    if (u->epoch != t->epoch) { u->epoch = t->epoch; u->kind = 0; }
    return u;
}
int gl_skip_glUniform1i(GLint location, GLint value) {
    Thread *t = thread();
    Uniform *u = uniform(t, location);
    if (!u) { if (t->program == ~0u) gl_cache_reset(); return 0; }
    if (u->kind == 1 && u->v.i == value) {
        if (!checking) return 1;
        GLint found = 0;
        HOST(glGetUniformiv, t->program, location, &found);
        return !wrong("uniform (integer)", value, found);
    }
    u->kind = 1; u->v.i = value;
    return 0;
}
/* Any other way to set uniforms: forget what is known about these locations. */
void gl_cache_uniforms(GLint location, GLsizei count) {
    Thread *t = thread();
    if (location < 0 || count <= 0) return;
    if (t->program == ~0u) { gl_cache_reset(); return; } /* of a program which is not known: forget all */
    for (GLsizei i = 0; i < count && location + i < LOCATIONS; i++) {
        Uniform *u = uniform(t, location + i);
        if (u) u->kind = 0;
    }
}
int gl_skip_glUniform4fv(GLint location, GLsizei count, const GLfloat *value) {
    Thread *t = thread();
    Uniform *u = count == 1 ? uniform(t, location) : 0;
    if (!u) { gl_cache_uniforms(location, count); return 0; }
    if (u->kind == 2 && !memcmp(u->v.f, value, sizeof u->v.f)) {
        if (!checking) return 1;
        GLfloat found[4] = {0};
        HOST(glGetUniformfv, t->program, location, found);
        /* compare as the driver would: -0 and 0 are the same value to it, the bits are what was remembered */
        return !wrong("uniform (4 floats)", 0, memcmp(found, value, sizeof found) != 0);
    }
    u->kind = 2; memcpy(u->v.f, value, sizeof u->v.f);
    return 0;
}
int gl_skip_glBindBuffer(GLenum target, GLuint buffer) {
    Thread *t = thread();
    if (target == GL_ARRAY_BUFFER) {
        if (t->array_buffer == buffer) return !CHECK("array buffer", buffer, integer(GL_ARRAY_BUFFER_BINDING));
        t->array_buffer = buffer;
    } else if (target == GL_ELEMENT_ARRAY_BUFFER) {
        if (t->element_buffer == buffer) return !CHECK("element buffer", buffer, integer(GL_ELEMENT_ARRAY_BUFFER_BINDING));
        t->element_buffer = buffer;
    }
    return 0;
}
/* the buffer this thread has bound to target, ~0 if that is not known */
GLuint gl_cache_bound_buffer(GLenum target) {
    Thread *t = thread();
    return !gl_cache ? ~0u : target == GL_ARRAY_BUFFER ? t->array_buffer
         : target == GL_ELEMENT_ARRAY_BUFFER ? t->element_buffer : ~0u;
}
int gl_skip_glBindVertexArray(GLuint array) {
    Thread *t = thread();
    if (t->vertex_array == array) return !CHECK("vertex array", array, integer(GL_VERTEX_ARRAY_BINDING));
    t->vertex_array = array;
    forget_arrays(t); /* attributes and the element buffer belong to the vertex array */
    return 0;
}
static int enable(GLuint index, int on) {
    Thread *t = thread();
    if (index >= ATTRIBS) return 0;
    u32 bit = 1u << index;
    if (t->enabled_known & bit && !(t->enabled & bit) == !on)
        return !CHECK("vertex attribute enabled", on, attribute(index, GL_VERTEX_ATTRIB_ARRAY_ENABLED));
    t->enabled_known |= bit;
    t->enabled = on ? t->enabled | bit : t->enabled & ~bit;
    return 0;
}
int gl_skip_glEnableVertexAttribArray(GLuint index) { return enable(index, 1); }
int gl_skip_glDisableVertexAttribArray(GLuint index) { return enable(index, 0); }
int gl_skip_glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,
                                  const void *pointer) {
    Thread *t = thread();
    if (index >= ATTRIBS) return 0;
    __typeof__(&t->pointer[0]) a = &t->pointer[index];
    if (t->array_buffer == ~0u) { a->known = 0; return 0; }
    if (a->known && a->size == size && a->type == type && !a->normalized == !normalized && a->stride == stride &&
        a->pointer == pointer && a->buffer == t->array_buffer) {
        if (!checking) return 1;
        void *found = 0;
        HOST(glGetVertexAttribPointerv, index, GL_VERTEX_ATTRIB_ARRAY_POINTER, &found);
        return !(wrong("attribute size", size, attribute(index, GL_VERTEX_ATTRIB_ARRAY_SIZE)) |
                 wrong("attribute type", type, attribute(index, GL_VERTEX_ATTRIB_ARRAY_TYPE)) |
                 wrong("attribute normalized", !!normalized, attribute(index, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED)) |
                 wrong("attribute stride", stride, attribute(index, GL_VERTEX_ATTRIB_ARRAY_STRIDE)) |
                 wrong("attribute buffer", a->buffer, attribute(index, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING)) |
                 wrong("attribute pointer", (long long)(uintptr_t)pointer, (long long)(uintptr_t)found));
    }
    a->known = 1; a->size = size; a->type = type; a->normalized = normalized; a->stride = stride;
    a->pointer = pointer; a->buffer = t->array_buffer;
    return 0;
}
int gl_skip_glVertexAttribDivisor(GLuint index, GLuint divisor) {
    Thread *t = thread();
    if (index >= ATTRIBS) return 0;
    if (t->divisor[index] == divisor)
        return !CHECK("attribute divisor", divisor, attribute(index, GL_VERTEX_ATTRIB_ARRAY_DIVISOR));
    t->divisor[index] = divisor;
    return 0;
}

/* GLWHO=1: which threads use GL. Threads are named by their Cpu. */
int gl_who;
static struct { Cpu *cpu; unsigned long long calls; } callers[16];
void gl_who_called(Cpu *c) {
    for (int i = 0; i < 16; i++) {
        if (!callers[i].cpu) callers[i].cpu = c;
        if (callers[i].cpu == c) { callers[i].calls++; return; }
    }
}
void gl_who_event(const char *what, u32 context) {
    if (gl_who) fprintf(stderr, "gl who: thread %p %s %08x\n", (void *)current_cpu, what, context);
}
void gl_who_report(void) {
    if (!gl_who) return;
    fprintf(stderr, "gl who: presented by %p; calls since the last report:", (void *)current_cpu);
    for (int i = 0; i < 16 && callers[i].cpu; i++) {
        if (callers[i].calls) fprintf(stderr, " %p %llu", (void *)callers[i].cpu, callers[i].calls);
        callers[i].calls = 0;
    }
    fprintf(stderr, "\n");
}
