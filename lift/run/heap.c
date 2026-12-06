/* Guest heap: 32 bit addresses, size classes with free lists. */
#include <pthread.h>
#include <string.h>
#include "runtime.h"

#define CLASSES 128
static u32 start, next, end, committed, freelist[CLASSES];
#define CHUNK 0x1000000u
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* Block layout: ... [capacity][class] payload; payload is 16 byte aligned. */
static unsigned size_class(u32 n, u32 *capacity) {
    u32 c = 32;
    unsigned k = 0;
    while (c < n) { /* four classes per power of two */
        u32 step = 8;
        while (step * 8 <= c) step *= 2;
        c += step < 16 ? 16 : step; k++;
    }
    *capacity = c;
    return k;
}
u32 heap_used(void) { return next - start; }
void heap_init(u32 base, u32 size) { start = base; next = committed = base; end = base + size; }

static u32 take(u32 n) {
    u32 capacity;
    unsigned k = size_class(n ? n : 1, &capacity);
    u32 p = freelist[k];
    if (p) freelist[k] = rd32(p);
    else {
        if (k >= CLASSES || capacity > end - next - 16) return 0;
        p = next + 16;
        u32 after = p + ((capacity + 15) & ~15u);
        while (after > committed) { /* memory is taken from the system as the heap grows */
            u32 chunk = end - committed < CHUNK ? end - committed : CHUNK;
            if (!chunk || guest_map(committed, chunk)) return 0;
            committed += chunk;
        }
        next = after;
    }
    wr32(p - 8, capacity); wr32(p - 4, k);
    return p;
}
u32 heap_alloc(u32 size, u32 align) {
    pthread_mutex_lock(&lock);
    u32 p;
    if (align <= 16) p = take(size);
    else { /* over-allocate and leave a marker pointing back */
        p = take(size + align);
        if (p) {
            u32 q = (p + align) & ~(align - 1);
            wr32(q - 8, p); wr32(q - 4, ~0u);
            p = q;
        }
    }
    pthread_mutex_unlock(&lock);
    return p;
}
u32 heap_size(u32 p) {
    if (rd32(p - 4) == ~0u) { u32 b = rd32(p - 8); return rd32(b - 8) - (p - b); }
    return rd32(p - 8);
}
void heap_free(u32 p) {
    if (!p) return;
    pthread_mutex_lock(&lock);
    if (rd32(p - 4) == ~0u) p = rd32(p - 8);
    u32 k = rd32(p - 4);
    if (k >= CLASSES) { fprintf(stderr, "bad free %08x\n", p); abort(); }
    wr32(p, freelist[k]); freelist[k] = p;
    pthread_mutex_unlock(&lock);
}
