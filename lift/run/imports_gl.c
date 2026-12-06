/* OpenGL as a dummy: everything succeeds and draws nothing. Functions that
   return something the game checks have a handler, all others return 0. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gl.h"
#include "runtime.h"

static u32 string(const char *s) {
    u32 p = heap_alloc(strlen(s) + 1, 16);
    strcpy((char *)host_ptr(p), s);
    return p;
}
static void gl_nothing(Cpu *c) { RET(0); }

/* DUMP=1: save some of the large textures the game uploads (video planes among
   them) as images in dump/, to check what it would draw. */
static void dump(u32 w, u32 h, u32 format, u32 type, u32 pixels) {
    static u32 seen, saved;
    static time_t last;
    if (!getenv("DUMP") || !pixels || w < 320 || h < 180) return;
    int bytes = format == 0x1903 || format == 0x1906 || format == 0x1909 ? 1
              : format == 0x1908 || format == 0x80E1 ? 4 : 0;
    u32 n = __atomic_add_fetch(&seen, 1, __ATOMIC_RELAXED);
    time_t now = time(0);
    if (now - last < 6 || saved >= 120 || w < 1024) return; /* one every few seconds */
    last = now;
    saved++;
    fprintf(stderr, "texture %u: %ux%u format %x type %x\n", n, w, h, format, type);
    if (!bytes || (type != 0x1401 && type != 0x8367)) return;
    char name[64];
    snprintf(name, sizeof name, "dump/%05u_%ux%u.%s", n, w, h, bytes == 1 ? "pgm" : "ppm");
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P%d\n%u %u\n255\n", bytes == 1 ? 5 : 6, w, h);
    const unsigned char *p = (const unsigned char *)host_ptr(pixels);
    for (u32 i = 0; i < w * h; i++, p += bytes) {
        if (bytes == 1) fputc(*p, f);
        else { fputc(p[format == 0x80E1 ? 2 : 0], f); fputc(p[1], f); fputc(p[format == 0x80E1 ? 0 : 2], f); }
    }
    fclose(f);
}
IMP(glTexImage2D) { dump(A(3), A(4), A(6), A(7), A(8)); RET(0); }
IMP(glTexSubImage2D) { dump(A(4), A(5), A(6), A(7), A(8)); RET(0); }
unsigned draw_calls;
u32 gl_create_context(void) { return heap_alloc(16, 16); }
int gl_make_current(u32 context) { (void)context; return 0; }
void gl_swap(void) {}
void gl_profile_report(unsigned frames) { (void)frames; }
static void gl_draw(Cpu *c) { __atomic_add_fetch(&draw_calls, 1, __ATOMIC_RELAXED); RET(0); }
static u32 ids = 1;
static void gen(Cpu *c) { for (u32 i = 0; i < A(0); i++) wr32(A(1) + 4 * i, ids++); }

/* Claim every extension the game's binary names: it checks the list. */
static u32 extensions(void) {
    static char list[1 << 16];
    size_t n = 0;
    const char *p = (const char *)host_ptr(0x08048000u), *end = (const char *)host_ptr(0x09909000u);
    for (; p < end - 8; p++) {
        if (memcmp(p, "GL_ARB_", 7) && memcmp(p, "GL_EXT_", 7)) continue;
        size_t len = strspn(p, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_");
        if (!p[len] && len > 7 && n + len + 2 < sizeof list) { memcpy(list + n, p, len); n += len; list[n++] = ' '; }
        p += len;
    }
    list[n] = 0;
    return string(list);
}
IMP(glGetString) {
    static u32 cache[5];
    static const char *text[] = {"stub", "stub", "3.3.0 stub", "", "3.30"};
    int k = A(0) == 0x8B8C ? 4 : A(0) - 0x1F00;
    if (k < 0 || k > 4) { RET(0); return; }
    if (!cache[k]) cache[k] = k == 3 ? extensions() : string(text[k]);
    RET(cache[k]);
}
IMP(glGetIntegerv) {
    u32 v = 16;
    switch (A(0)) {
    case 0x821B: v = 3; break;            /* major version */
    case 0x821C: v = 3; break;            /* minor version */
    case 0x821D: v = 0; break;            /* number of extensions */
    case 0x0D33: case 0x84E8: v = 8192; break; /* texture and renderbuffer size */
    }
    wr32(A(1), v);
}
IMP(glGenTextures) { gen(c); }
IMP(glGenBuffers) { gen(c); }
IMP(glGenBuffersARB) { gen(c); }
IMP(glGenFramebuffers) { gen(c); }
IMP(glGenFramebuffersEXT) { gen(c); }
IMP(glGenRenderbuffers) { gen(c); }
IMP(glGenRenderbuffersEXT) { gen(c); }
IMP(glGenVertexArrays) { gen(c); }
IMP(glGenQueries) { gen(c); }
IMP(glGenQueriesARB) { gen(c); }
IMP(glGenProgramsARB) { gen(c); }
IMP(glCreateProgram) { RET(ids++); }
IMP(glCreateShader) { RET(ids++); }
IMP(glCreateProgramObjectARB) { RET(ids++); }
IMP(glCreateShaderObjectARB) { RET(ids++); }
static void status(Cpu *c) { u32 p = A(1); wr32(A(2), p == 0x8B81 || p == 0x8B82 ? 1 : 0); }
IMP(glGetShaderiv) { status(c); }
IMP(glGetProgramiv) { status(c); }
IMP(glGetObjectParameterivARB) { status(c); }
IMP(glCheckFramebufferStatus) { RET(0x8CD5); }
IMP(glCheckFramebufferStatusEXT) { RET(0x8CD5); }
IMP(glFenceSync) { RET(ids++); }
IMP(glClientWaitSync) { RET(0x911A); }

#define NOTHING(name) IMP(name) { gl_nothing(c); }
NOTHING(glAlphaFunc) NOTHING(glBindTexture) NOTHING(glClear) NOTHING(glClearColor) NOTHING(glClearDepth)
NOTHING(glClearStencil) NOTHING(glColorMask) NOTHING(glCopyTexSubImage2D) NOTHING(glCullFace)
IMP(glDrawRangeElements) { gl_draw(c); }
IMP(glDrawElementsBaseVertex) { gl_draw(c); }
IMP(glDrawRangeElementsBaseVertex) { gl_draw(c); }
IMP(glDrawElementsInstancedARB) { gl_draw(c); }
NOTHING(glDeleteTextures) NOTHING(glDepthFunc) NOTHING(glDepthMask) NOTHING(glDisable)
IMP(glDrawArrays) { gl_draw(c); }
NOTHING(glDrawBuffer) NOTHING(glEnable)
IMP(glDrawElements) { gl_draw(c); } NOTHING(glFinish) NOTHING(glFlush)
NOTHING(glFrontFace) NOTHING(glGetTexImage) NOTHING(glLineWidth) NOTHING(glPixelStorei) NOTHING(glPolygonMode)
NOTHING(glReadBuffer) NOTHING(glReadPixels) NOTHING(glScissor) NOTHING(glStencilFunc) NOTHING(glStencilMask)
NOTHING(glStencilOp) NOTHING(glTexParameteri) NOTHING(glViewport)

/* Buffer objects need real memory: the game writes to mapped buffers and reads
   vertices back from them (CPU skinning and blending). */
enum { BUFFERS = 1 << 18, TARGETS = 8 };
static struct { u32 data, size; } buffers[BUFFERS];
static u32 bound[TARGETS];
static int target_slot(u32 t) {
    switch (t) {
    case 0x8892: return 0; /* array */
    case 0x8893: return 1; /* element array */
    case 0x88EB: return 2; /* pixel pack */
    case 0x88EC: return 3; /* pixel unpack */
    case 0x8A11: return 4; /* uniform */
    case 0x8F36: return 5; /* copy read */
    case 0x8F37: return 6; /* copy write */
    }
    return 7;
}
static void bind(Cpu *c) { bound[target_slot(A(0))] = A(1) < BUFFERS ? A(1) : 0; }
static void reserve(u32 id, u32 size) {
    if (size <= buffers[id].size) return;
    u32 data = heap_alloc(size, 16);
    memset(host_ptr(data), 0, size);
    if (buffers[id].data) {
        memcpy(host_ptr(data), host_ptr(buffers[id].data), buffers[id].size);
        heap_free(buffers[id].data);
    }
    buffers[id].data = data;
    buffers[id].size = size;
}
static void buffer_data(Cpu *c) { /* target, size, data, usage */
    u32 id = bound[target_slot(A(0))];
    if (!id) return;
    reserve(id, A(1));
    if (A(2)) memcpy(host_ptr(buffers[id].data), P(2), A(1));
}
static void buffer_sub_data(Cpu *c) { /* target, offset, size, data */
    u32 id = bound[target_slot(A(0))];
    if (!id || !A(3)) return;
    reserve(id, A(1) + A(2));
    memcpy(host_ptr(buffers[id].data + A(1)), P(3), A(2));
}
IMP(glBindBuffer) { bind(c); RET(0); }
IMP(glBindBufferARB) { bind(c); RET(0); }
IMP(glBufferData) { buffer_data(c); RET(0); }
IMP(glBufferDataARB) { buffer_data(c); RET(0); }
IMP(glBufferSubData) { buffer_sub_data(c); RET(0); }
IMP(glBufferSubDataARB) { buffer_sub_data(c); RET(0); }
IMP(glMapBuffer) { RET(buffers[bound[target_slot(A(0))]].data); }
IMP(glMapBufferARB) { RET(buffers[bound[target_slot(A(0))]].data); }
IMP(glMapBufferRange) { /* target, offset, length, access */
    u32 id = bound[target_slot(A(0))];
    if (!id) { RET(0); return; }
    reserve(id, A(1) + A(2));
    RET(buffers[id].data + A(1));
}
IMP(glUnmapBuffer) { RET(1); }
IMP(glUnmapBufferARB) { RET(1); }
static void delete_buffers(Cpu *c) {
    for (u32 i = 0; i < A(0); i++) {
        u32 id = rd32(A(1) + 4 * i);
        if (!id || id >= BUFFERS || !buffers[id].data) continue;
        heap_free(buffers[id].data);
        buffers[id].data = buffers[id].size = 0;
    }
}
IMP(glDeleteBuffers) { delete_buffers(c); RET(0); }
IMP(glDeleteBuffersARB) { delete_buffers(c); RET(0); }
IMP(glXGetProcAddressARB) {
    const char *name = S(0);
    Import fn = find_import(name);
    RET(fake_function(name, fn ? fn : gl_nothing));
}
IMP(glXQueryVersion) { wr32(A(1), 1); wr32(A(2), 4); RET(1); }
IMP(glXGetClientString) { RET(string("")); }
