/* The lifted test functions as a Switch homebrew: run every (function, seed) that
   completed on x86 and compare the state hash with the x86 one (see hash.mk).
   Without __SWITCH__ the same program builds for qemu to check it beforehand. */
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#define GAME_PATH "romfs:/Buddha.bin.x86"
#define REF_PATH "romfs:/ref.bin"
#define LOG_PATH "sdmc:/brutal-difftest2.txt"
#else
#include <time.h>
#define GAME_PATH "build/switch/romfs/Buddha.bin.x86"
#define REF_PATH "build/switch/romfs/ref.bin"
#define LOG_PATH "build/switch/host-log.txt"
#endif
#include "table.h"

#define IMAGE_ADDR 0x08048000u
#define IMAGE_END 0x0996f000u
#define DATA_ADDR 0x20000000u
#define DATA_SIZE 0x10000u
#define STACK_ADDR 0x30000000u
#define STACK_SIZE 0x10000u
#define RET_ADDR 0x11111110u

typedef struct { u32 r[8]; u8 xmm[128]; } State;
static State g_in;
u8 *g_seg[3];
const u32 g_seg_addr[3] = {IMAGE_ADDR, DATA_ADDR, STACK_ADDR};
const u32 g_seg_size[3] = {IMAGE_END - IMAGE_ADDR, DATA_SIZE, STACK_SIZE};

static jmp_buf escape;
enum { E_TRAP = 1, E_MEMORY };
_Noreturn void guest_fault(u32 addr) { (void)addr; longjmp(escape, E_MEMORY); }
void guest_trap(Cpu *c, u32 addr) { (void)c; (void)addr; longjmp(escape, E_TRAP); }
void guest_import(Cpu *c, unsigned n) { (void)c; (void)n; longjmp(escape, E_TRAP); }
void guest_rdtsc(Cpu *c) { (void)c; longjmp(escape, E_TRAP); }
void guest_cpuid(Cpu *c) { (void)c; longjmp(escape, E_TRAP); }

static const Entry *find(u32 a) {
    unsigned lo = 0, hi = g_count;
    while (lo < hi) {
        unsigned m = (lo + hi) / 2;
        if (g_table[m].addr == a) return &g_table[m];
        if (g_table[m].addr < a) lo = m + 1; else hi = m;
    }
    return 0;
}
void guest_indirect(Cpu *c, u32 target) {
    const Entry *e = find(target);
    if (!e) longjmp(escape, E_TRAP);
    e->fn(c);
}

#include "regions.h"
static void writable(u8 *p, u32 size, int on) { (void)p; (void)size; (void)on; }
#include "state.h"
#include "hash.h"

static FILE *logfile;
static void show(void) {
#ifdef __SWITCH__
    consoleUpdate(NULL);
#else
    fflush(stdout);
#endif
}
/* The log must survive a crash or a power off. */
static void sync_log(void) {
    if (logfile) { fflush(logfile); fsync(fileno(logfile)); }
}
static void say(const char *format, ...) { /* screen and log file */
    va_list a;
    va_start(a, format); vprintf(format, a); va_end(a);
    if (logfile) { va_start(a, format); vfprintf(logfile, format, a); va_end(a); sync_log(); }
    show();
}

static u64 now_ns(void) {
#ifdef __SWITCH__
    return armTicksToNs(armGetSystemTick());
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000u + t.tv_nsec;
#endif
}

static u8 *read_file(const char *path, long *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); *size = ftell(f); rewind(f);
    u8 *p = malloc(*size);
    if (p && fread(p, 1, *size, f) != (size_t)*size) { free(p); p = 0; }
    fclose(f);
    return p;
}

static void add_region(u32 addr, u32 size) {
    Region *r = &regions[nregions++];
    r->addr = addr; r->size = size; r->init = malloc(size); r->result = 0;
}

/* ELF32 header fields, read by offset: newlib has no usable <elf.h>. */
static u32 le32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }

static const char *setup(void) {
    for (int i = 0; i < 3; i++)
        if (!(g_seg[i] = aligned_alloc(4096, (g_seg_size[i] + 16 + 4095) & ~4095u))) return "out of memory";
    memset(g_seg[0], 0, g_seg_size[0] + 16);
    long size;
    u8 *file = read_file(GAME_PATH, &size);
    if (!file) return "cannot read " GAME_PATH;
    const u8 *ph = file + le32(file + 28);
    unsigned count = file[44] | file[45] << 8;
    for (unsigned i = 0; i < count; i++, ph += 32) {
        if (le32(ph) != 1) continue; /* PT_LOAD */
        u32 offset = le32(ph + 4), vaddr = le32(ph + 8), filesz = le32(ph + 16), memsz = le32(ph + 20);
        if (vaddr < IMAGE_ADDR || vaddr + memsz > IMAGE_END) return "unexpected program segment";
        memcpy(g_seg[0] + (vaddr - IMAGE_ADDR), file + offset, filesz);
    }
    ph = file + le32(file + 28);
    for (unsigned i = 0; i < count; i++, ph += 32) {
        if (le32(ph) != 1 || !(le32(ph + 24) & 2)) continue; /* writable */
        u32 lo = le32(ph + 8) & ~0xfffu, hi = (le32(ph + 8) + le32(ph + 20) + 0xfff) & ~0xfffu;
        add_region(lo, hi - lo);
        if (!regions[nregions - 1].init) return "out of memory";
        memcpy(regions[nregions - 1].init, GPTR(lo), hi - lo);
    }
    free(file);
    add_region(DATA_ADDR, DATA_SIZE);
    add_region(STACK_ADDR, STACK_SIZE);
    if (!regions[nregions - 2].init || !regions[nregions - 1].init) return "out of memory";
    return 0;
}

typedef struct { u32 addr, seed; u64 hash, canon; } Ref;

static void run(void) {
    const char *error = setup();
    if (error) { say("error: %s\n", error); return; }
    long size;
    Ref *ref = (Ref *)read_file(REF_PATH, &size);
    if (!ref) { say("error: cannot read " REF_PATH "\n"); return; }
    unsigned n = size / sizeof *ref, identical = 0, nan = 0, differ = 0, memory = 0, trap = 0;
    u64 in_code = 0, start = now_ns();
    say("Brutal Legend lifter test: %u runs, reference = x86 with double\n", n);
    for (unsigned i = 0; i < n; i++) {
        const Entry *e = find(ref[i].addr);
        if (!e) { say("missing function %08x\n", ref[i].addr); return; }
        if (logfile && (!i || ref[i].addr != ref[i - 1].addr)) {
            fprintf(logfile, "at %u: %08x seed %u\n", i, ref[i].addr, ref[i].seed);
            sync_log();
        }
        prepare(e->addr, ref[i].seed);
        reset();
        static Cpu c;
        memset(&c, 0, sizeof c);
        Reg *r[] = {&c.a, &c.c, &c.d, &c.bx, &c.sp, &c.bp, &c.si, &c.di};
        for (int k = 0; k < 8; k++) r[k]->e = g_in.r[k];
        memcpy(c.x, g_in.xmm, 128);
        c.fcw = 0x37f;
        int why = setjmp(escape);
        if (!why) {
            u64 t = now_ns();
            e->fn(&c);
            in_code += now_ns() - t;
            if (state_hash(&c, 0) == ref[i].hash) identical++;
            else if (state_hash(&c, 1) == ref[i].canon) nan++;
            else { differ++; say("differs: %08x seed %u\n", ref[i].addr, ref[i].seed); }
        } else {
            if (why == E_MEMORY) memory++; else trap++;
            if (logfile) fprintf(logfile, "aborted: %08x seed %u (%s)\n", ref[i].addr, ref[i].seed,
                                 why == E_MEMORY ? "memory" : "trap");
        }
        if (i % 250 == 249) {
            printf("  %u / %u (at %08x)\r", i + 1, n, ref[i].addr);
            show();
#ifdef __SWITCH__
            if (!appletMainLoop()) return;
#endif
        }
    }
    say("\nidentical           %6u\nonly NaN bits       %6u\ndifferent           %6u\n"
        "aborted, memory     %6u\naborted, trap       %6u\n", identical, nan, differ, memory, trap);
    say("time in lifted code %.3f s, total %.1f s\n", in_code / 1e9, (now_ns() - start) / 1e9);
}

int main(void) {
#ifdef __SWITCH__
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    appletSetMediaPlaybackState(true); /* no dimming or auto sleep while testing */
    Result rc = romfsInit();
    logfile = fopen(LOG_PATH, "w");
    if (R_FAILED(rc)) say("error: romfs 0x%x\n", rc);
    else run();
    if (logfile) { fclose(logfile); logfile = 0; }
    printf("\nlog: " LOG_PATH "\npress + to exit\n");
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
        consoleUpdate(NULL);
    }
    romfsExit();
    consoleExit(NULL);
#else
    logfile = fopen(LOG_PATH, "w");
    run();
    if (logfile) fclose(logfile);
#endif
    return 0;
}
