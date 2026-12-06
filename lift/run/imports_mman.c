/* Page mappings in their own part of the guest space. The game maps little, all
   of it anonymous; released blocks are kept and reused. */
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include "runtime.h"

#define MAP_LO 0x80000000u
#define MAP_HI 0xf0000000u
#define BLOCKS 4096
static struct { u32 addr, len; int used; } blocks[BLOCKS];
static unsigned count;
static u32 top = MAP_LO;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* cuts block i after len bytes */
static void split(unsigned i, u32 len) {
    if (blocks[i].len <= len || count == BLOCKS) return;
    blocks[count] = blocks[i];
    blocks[count].addr += len; blocks[count++].len -= len;
    blocks[i].len = len;
}
static u32 take(u32 len) {
    if (!len || len > MAP_HI - MAP_LO) return ~0u;
    for (unsigned i = 0; i < count; i++)
        if (!blocks[i].used && blocks[i].len >= len) {
            split(i, len);
            blocks[i].used = 1;
            memset(host_ptr(blocks[i].addr), 0, len);
            return blocks[i].addr;
        }
    u32 size = (len + 0xffffu) & ~0xffffu;
    if (count + 2 > BLOCKS) return ~0u;
    for (int r = 1; r; top += r ? 0x10000 : 0) { /* skip what the host itself occupies */
        if (size > MAP_HI - top) return ~0u;
        r = guest_map(top, size);
        if (r < 0) return ~0u;
    }
    unsigned i = count++;
    blocks[i].addr = top; blocks[i].len = size; blocks[i].used = 1;
    top += size;
    split(i, len);
    if (count > i + 1) blocks[count - 1].used = 0;
    return blocks[i].addr;
}
static void release(u32 addr, u32 len) {
    for (unsigned i = 0; i < count; i++) {
        if (!blocks[i].used || addr < blocks[i].addr || addr >= blocks[i].addr + blocks[i].len) continue;
        if (addr > blocks[i].addr) { split(i, addr - blocks[i].addr); continue; } /* the tail comes later */
        split(i, len);
        blocks[i].used = 0;
        if (len <= blocks[i].len) return;
        addr += blocks[i].len; len -= blocks[i].len;
        i = ~0u;
    }
}
static u32 pages(u32 len) { return (len + 4095) & ~4095u; }

IMP(mmap) { /* addr, len, prot, flags, fd, offset */
    u32 len = pages(A(1));
    if (A(3) & 0x10) die(c, "mmap at a fixed address %08x is not supported", A(0));
    pthread_mutex_lock(&lock);
    u32 p = take(len);
    pthread_mutex_unlock(&lock);
    if (getenv("MEMORY")) fprintf(stderr, "mmap +%u flags %x fd %d -> %08x (heap %u MB)\n", len, A(3), A(4), p, heap_used() >> 20);
    if (p != ~0u && !(A(3) & 0x20)) { /* a file: a private copy of its contents */
        off_t here = lseek(A(4), 0, SEEK_CUR);
        if (lseek(A(4), A(5), SEEK_SET) < 0 || read(A(4), host_ptr(p), A(1)) < 0) p = ~0u;
        lseek(A(4), here, SEEK_SET);
    }
    RET(p);
}
IMP(munmap) {
    pthread_mutex_lock(&lock);
    release(A(0), pages(A(1)));
    pthread_mutex_unlock(&lock);
    RET(0);
}
IMP(mremap) {
    u32 old = A(0), old_len = pages(A(1)), len = pages(A(2)), flags = A(3);
    pthread_mutex_lock(&lock);
    u32 p = old;
    if (len < old_len) release(old + len, old_len - len);
    else if (len > old_len) {
        p = flags & 1 /* MREMAP_MAYMOVE */ ? take(len) : ~0u;
        if (p != ~0u) { memcpy(host_ptr(p), host_ptr(old), old_len); release(old, old_len); }
    }
    pthread_mutex_unlock(&lock);
    RET(p);
}
