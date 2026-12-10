/* Exercise the handwritten guest/host pointer ABI without a GL driver.
   Unused runtime paths are removed by --gc-sections. */
#define _GNU_SOURCE
#include <assert.h>
#include <sys/mman.h>
#include "../../gl/real.h"
#undef IMP
#define IMP(name) static void imp_##name(Cpu *c)
#undef GL_VIA_THREAD
#define GL_VIA_THREAD(name) /* single-threaded test */
#undef GL_COUNTED
#define GL_COUNTED(name) /* no profiling in the test */
#include "../../gl/real.c"

int gl_cache, gl_checking;
static GLuint binding = 7;
static unsigned writes;
u32 heap_alloc(u32 size, u32 align) { (void)align; assert(size <= 256); return 0x10003000; }
void heap_free(u32 p) { (void)p; }
_Noreturn void bad_host_pointer(const void *p) { (void)p; abort(); }
static void get_integer(GLenum name, GLint *out) { (void)name; *out = binding; }
static void get_size(GLenum target, GLenum name, GLint *out) { (void)target; (void)name; *out = 256; }
static void bind_buffer(GLenum target, GLuint id) { (void)target; binding = id; }
static void read_buffer(GLenum target, GLintptr offset, GLsizeiptr size, void *out) {
    (void)target; (void)offset; memset(out, 0x42, size);
}
static void write_buffer(GLenum target, GLintptr offset, GLsizeiptr size, const void *data) {
    (void)target; assert(binding == 5); assert(offset == 16 && size == 32);
    assert(data == host_ptr(0x10003010)); writes++;
}
static void get_attrib(GLuint index, GLenum name, void **out) {
    (void)name; *out = index ? gl_pointer(0x10004000) : (void *)32;
}
static void *resolve(const char *name) {
    if (!strcmp(name, "glGetIntegerv")) return get_integer;
    if (!strcmp(name, "glGetBufferParameteriv")) return get_size;
    if (!strcmp(name, "glBindBuffer")) return bind_buffer;
    if (!strcmp(name, "glGetBufferSubData")) return read_buffer;
    if (!strcmp(name, "glBufferSubData")) return write_buffer;
    if (!strcmp(name, "glGetVertexAttribPointerv")) return get_attrib;
    abort();
}
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
    return (__eglMustCastToProperFunctionPointerType)resolve(name);
}
static void args(Cpu *c, u32 a, u32 b, u32 d, u32 e) {
    wr32(c->sp.e + 4, a); wr32(c->sp.e + 8, b);
    wr32(c->sp.e + 12, d); wr32(c->sp.e + 16, e);
}
int main(void) {
    void *address = host_ptr(0x10000000);
    assert(mmap(address, 0x10000, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == address);
    resolver = resolve;
    Cpu c = {0}; c.sp.e = 0x10001000;
    const u32 out = 0x10002000;
    wr32(out + 4, 0xdeadbeef);
    args(&c, 0, GL_VERTEX_ATTRIB_ARRAY_POINTER, out, 0);
    imp_glGetVertexAttribPointerv(&c);
    assert(rd32(out) == 32 && rd32(out + 4) == 0xdeadbeef);
    args(&c, 1, GL_VERTEX_ATTRIB_ARRAY_POINTER, out, 0);
    imp_glGetVertexAttribPointervARB(&c);
    assert(rd32(out) == 0x10004000 && rd32(out + 4) == 0xdeadbeef);
    args(&c, 5, 16, 32, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
    imp_glMapNamedBufferRangeEXT(&c);
    assert(c.a.e == 0x10003010 && binding == 7);
    args(&c, 5, GL_BUFFER_MAP_POINTER, out, 0);
    imp_glGetNamedBufferPointervEXT(&c);
    assert(rd32(out) == 0x10003010 && rd32(out + 4) == 0xdeadbeef);
    binding = 5;
    args(&c, GL_ARRAY_BUFFER, GL_BUFFER_MAP_POINTER, out, 0);
    imp_glGetBufferPointerv(&c);
    assert(rd32(out) == 0x10003010 && rd32(out + 4) == 0xdeadbeef);
    imp_glGetBufferPointervARB(&c);
    assert(rd32(out) == 0x10003010 && rd32(out + 4) == 0xdeadbeef);
    binding = 7;
    args(&c, 5, 0, 0, 0);
    imp_glUnmapNamedBufferEXT(&c);
    assert(c.a.e == 1 && writes == 1 && binding == 7);
    args(&c, 5, GL_BUFFER_MAP_POINTER, out, 0);
    imp_glGetNamedBufferPointervEXT(&c);
    assert(rd32(out) == 0 && rd32(out + 4) == 0xdeadbeef);
    puts("GL pointer ABI, named map/writeback and binding restoration: ok");
    return 0;
}
