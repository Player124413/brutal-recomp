/* Cross-platform test: run the lifted functions from the same random states as
   difftest and print a hash of the resulting state per seed. Build for x86 and
   ARM64 (both FP_DOUBLE) and compare the outputs with cmphash.py. */
#define _GNU_SOURCE
#include <elf.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "table.h"

#define DATA_ADDR 0x20000000u
#define DATA_SIZE 0x10000u
#define STACK_ADDR 0x30000000u
#define STACK_SIZE 0x10000u
#define SEEDS 40
#define RET_ADDR 0x11111110u

typedef struct { u32 r[8]; u8 xmm[128]; } State;
static State g_in;
uintptr_t g_base; /* 0: guest addresses are host addresses */

static sigjmp_buf escape;
static void leave(void) { siglongjmp(escape, 2); }
void guest_trap(Cpu *c, u32 addr) { (void)c; (void)addr; leave(); abort(); }
void guest_import(Cpu *c, unsigned n) { (void)c; (void)n; leave(); }
void guest_rdtsc(Cpu *c) { (void)c; leave(); }
void guest_cpuid(Cpu *c) { (void)c; leave(); }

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
    if (!e) leave();
    e->fn(c);
}

#include "common.h"

#include "hash.h"

static volatile int last_signal;
static volatile unsigned long long fault_addr;

/* ONLY=<hex address> SEED=<n> DUMP=<file>: write the final state of that run. */
static void dump(const Cpu *c, u32 fn, int s) {
    const char *path = getenv("DUMP"), *only = getenv("ONLY"), *seed_s = getenv("SEED");
    if (!path || !only || !seed_s || strtoul(only, 0, 16) != fn || atoi(seed_s) != s) return;
    FILE *f = fopen(path, "w");
    const Reg *r[] = {&c->a, &c->c, &c->d, &c->bx, &c->sp, &c->bp, &c->si, &c->di};
    for (int i = 0; i < 8; i++) fprintf(f, "r%d %08x\n", i, r[i]->e);
    for (int i = 0; i < 32; i++) fprintf(f, "xmm%d.%d %08x\n", i / 4, i % 4, c->x[i / 4].d[i % 4]);
    for (int i = 0; i < 8; i++) { double v = c->st[i]; u64 u; memcpy(&u, &v, 8); fprintf(f, "st%d %016llx\n", i, (unsigned long long)u); }
    for (int i = 0; i < nregions; i++)
        for (u32 k = 0; k < regions[i].size; k += 4) {
            u32 w; memcpy(&w, (void *)(uintptr_t)(regions[i].addr + k), 4);
            u32 init; memcpy(&init, regions[i].init + k, 4);
            if (w != init) fprintf(f, "%08x %08x (init %08x)\n", regions[i].addr + k, w, init);
        }
    for (int i = 0; i < nregions; i++) {
        fprintf(f, "region %08x size %x\n", regions[i].addr, regions[i].size);
        for (u32 k = 0; k < regions[i].size; k += 4) {
            u32 w; memcpy(&w, (void *)(uintptr_t)(regions[i].addr + k), 4);
            if (w) fprintf(f, "m %08x %08x\n", regions[i].addr + k, w);
        }
    }
    fprintf(f, "top %u\n", c->top);
    fclose(f);
}

static void on_fault(int sig, siginfo_t *info, void *context) {
    (void)context;
    last_signal = sig; fault_addr = (uintptr_t)info->si_addr;
    siglongjmp(escape, sig == SIGALRM ? 3 : 1);
}

static void test_function(const Entry *e, FILE *out) {
    static u8 altstack[1 << 16];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack};
    sigaltstack(&ss, 0);
    struct sigaction sa = {.sa_sigaction = on_fault, .sa_flags = SA_ONSTACK | SA_NODEFER | SA_SIGINFO};
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGALRM};
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, 0);
    for (volatile int s = 0; s < SEEDS; s++) {
        prepare(e->addr, s);
        reset();
        static Cpu c;
        memset(&c, 0, sizeof c);
        Reg *r[] = {&c.a, &c.c, &c.d, &c.bx, &c.sp, &c.bp, &c.si, &c.di};
        for (int i = 0; i < 8; i++) r[i]->e = g_in.r[i];
        memcpy(c.x, g_in.xmm, 128);
        c.fcw = 0x37f;
        int why = sigsetjmp(escape, 1);
        if (why) {
            alarm(0);
            char kind[40];
            if (why == 2) strcpy(kind, "trap");
            else if (why == 3) strcpy(kind, "timeout");
            else snprintf(kind, sizeof kind, "signal%d@%llx", last_signal, fault_addr);
            fprintf(out, "%08x\t%d\t%s\t-\t-\n", e->addr, s, kind);
        } else {
            alarm(5);
            e->fn(&c);
            alarm(0);
            dump(&c, e->addr, s);
            fprintf(out, "%08x\t%d\tok\t%016llx\t%016llx\n", e->addr, s,
                    (unsigned long long)state_hash(&c, 0), (unsigned long long)state_hash(&c, 1));
        }
        fflush(out);
    }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: hashrun BINARY hashes.tsv\n"); return 1; }
    load_game(argv[1]);
    map_fixed(DATA_ADDR, DATA_SIZE); add_region(DATA_ADDR, DATA_SIZE);
    map_fixed(STACK_ADDR, STACK_SIZE); add_region(STACK_ADDR, STACK_SIZE);
    FILE *out = fopen(argv[2], "w");
    unsigned crashed = 0;
    for (unsigned i = 0; i < g_count; i++) {
        if (!g_table[i].root) continue;
        const char *only = getenv("ONLY");
        if (only && strtoul(only, 0, 16) != g_table[i].addr) continue;
        fflush(out);
        pid_t pid = fork();
        if (!pid) { test_function(&g_table[i], out); _exit(0); }
        int status;
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status)) crashed++;
        fseek(out, 0, SEEK_END);
    }
    printf("functions crashing the harness: %u\n", crashed);
    return 0;
}
