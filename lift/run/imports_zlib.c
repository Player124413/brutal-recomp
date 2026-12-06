/* zlib: a host z_stream per guest z_stream, whose "state" field holds its index.
   i386 layout: next_in 0, avail_in 4, total_in 8, next_out 12, avail_out 16,
   total_out 20, msg 24, state 28, ..., adler 48. */
#include <pthread.h>
#include <string.h>
#include <zlib.h>
#include "runtime.h"

#define STREAMS 1024
static z_stream *streams[STREAMS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static u32 create(Cpu *c, u32 g) {
    pthread_mutex_lock(&lock);
    u32 i = 1;
    while (i < STREAMS && streams[i]) i++;
    if (i == STREAMS) die(c, "too many zlib streams");
    streams[i] = calloc(1, sizeof(z_stream));
    pthread_mutex_unlock(&lock);
    wr32(g + 28, i);
    return i;
}
static void load(z_stream *s, u32 g) {
    s->next_in = host_ptr(rd32(g)); s->avail_in = rd32(g + 4); s->total_in = rd32(g + 8);
    s->next_out = host_ptr(rd32(g + 12)); s->avail_out = rd32(g + 16); s->total_out = rd32(g + 20);
}
static void store(const z_stream *s, u32 g) {
    wr32(g, guest_address(s->next_in)); wr32(g + 4, s->avail_in); wr32(g + 8, s->total_in);
    wr32(g + 12, guest_address(s->next_out)); wr32(g + 16, s->avail_out); wr32(g + 20, s->total_out);
    wr32(g + 24, 0); wr32(g + 48, s->adler);
}
static z_stream *get(Cpu *c, u32 g) {
    u32 i = rd32(g + 28);
    if (!i || i >= STREAMS || !streams[i]) die(c, "bad zlib stream %08x", g);
    return streams[i];
}
static void drop(u32 g) {
    u32 i = rd32(g + 28);
    free(streams[i]); streams[i] = 0; wr32(g + 28, 0);
}
#define CALL(expr) do { u32 g = A(0); z_stream *s = get(c, g); load(s, g); int r = (expr); store(s, g); RET(r); } while (0)

IMP(inflateInit_) { u32 g = A(0); z_stream *s = streams[create(c, g)]; load(s, g); int r = inflateInit(s); store(s, g); RET(r); }
IMP(deflateInit_) { u32 g = A(0), level = A(1); z_stream *s = streams[create(c, g)]; load(s, g); int r = deflateInit(s, (int)level); store(s, g); RET(r); }
IMP(inflate) { CALL(inflate(s, A(1))); }
IMP(deflate) { CALL(deflate(s, A(1))); }
IMP(inflateReset) { CALL(inflateReset(s)); }
IMP(inflateEnd) { u32 g = A(0); int r = inflateEnd(get(c, g)); drop(g); RET(r); }
IMP(deflateEnd) { u32 g = A(0); int r = deflateEnd(get(c, g)); drop(g); RET(r); }
IMP(compressBound) { RET(compressBound(A(0))); }
IMP(compress2) { uLongf n = rd32(A(1)); int r = compress2(P(0), &n, P(2), A(3), (int)A(4)); wr32(A(1), n); RET(r); }
IMP(uncompress) { uLongf n = rd32(A(1)); int r = uncompress(P(0), &n, P(2), A(3)); wr32(A(1), n); RET(r); }
