/* Shared test setup: map the game, build a reproducible random state.
   The includer defines State g_in, DATA_*, STACK_*, SEEDS and RET_ADDR. */
/* ---- memory ---- */
#include "regions.h"

static void *map_fixed(u32 addr, u32 size) {
    void *p = mmap((void *)(uintptr_t)addr, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); exit(1); }
    return p;
}

/* The snapshots live in host memory, which random guest pointers can hit (on x86
   the host shares the 32 bit address space). Keep them read-only during runs. */
static u8 *snapshot(u32 size) {
    void *p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); exit(1); }
    return p;
}
static void writable(u8 *p, u32 size, int on) {
    if (mprotect(p, size, on ? PROT_READ | PROT_WRITE : PROT_READ)) { perror("mprotect"); exit(1); }
}
static void add_region(u32 addr, u32 size) {
    Region *r = &regions[nregions++];
    r->addr = addr; r->size = size; r->init = snapshot(size); r->result = snapshot(size);
}

static void load_game(const char *path) {
    int fd = open(path, O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st)) { perror(path); exit(1); }
    u8 *file = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    Elf32_Ehdr *eh = (void *)file;
    Elf32_Phdr *ph = (void *)(file + eh->e_phoff);
    u32 mapped_to = 0;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        u32 lo = ph[i].p_vaddr & ~0xfffu, hi = (ph[i].p_vaddr + ph[i].p_memsz + 0xfff) & ~0xfffu;
        if (lo < mapped_to) lo = mapped_to;
        if (hi > lo) map_fixed(lo, hi - lo);
        mapped_to = hi;
        memcpy((void *)(uintptr_t)ph[i].p_vaddr, file + ph[i].p_offset, ph[i].p_filesz);
    }
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        u32 lo = ph[i].p_vaddr & ~0xfffu, hi = (ph[i].p_vaddr + ph[i].p_memsz + 0xfff) & ~0xfffu;
        if (ph[i].p_flags & PF_W) add_region(lo, hi - lo);
        else mprotect((void *)(uintptr_t)lo, hi - lo,
                      PROT_READ | (ph[i].p_flags & PF_X ? PROT_EXEC : 0));
    }
    for (int i = 0; i < nregions; i++)
        memcpy(regions[i].init, (void *)(uintptr_t)regions[i].addr, regions[i].size);
}

#include "state.h"
