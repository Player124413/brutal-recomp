/* Differential test: run original and lifted function from an identical state.
   32-bit x86 only; the game's segments are mapped at their original addresses. */
#define _GNU_SOURCE
#include <elf.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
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

typedef struct { u32 r[8]; u8 xmm[128]; u8 fsave[108]; } State;
State g_in, g_out;
u32 g_target, host_esp;
uintptr_t g_base; /* 0: guest addresses are host addresses */
void run_orig(void);
extern char orig_return[];

static sigjmp_buf escape;
static const char *trap_why;
static u32 trap_addr;

static void leave(const char *why, u32 addr) { trap_why = why; trap_addr = addr; siglongjmp(escape, 2); }
void guest_trap(Cpu *c, u32 addr) { (void)c; leave("trap", addr); abort(); }
void guest_import(Cpu *c, unsigned n) { (void)c; leave(g_imports[n], 0); }
void guest_rdtsc(Cpu *c) { (void)c; leave("rdtsc", 0); }
void guest_cpuid(Cpu *c) { (void)c; leave("cpuid", 0); }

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
    if (!e) leave("indirect target missing", target);
    e->fn(c);
}

#define RET_ADDR ((u32)(uintptr_t)orig_return)
#include "common.h"

/* ---- comparison ---- */
typedef struct { int ran, same, differ, orig_fault; double max_rel; char first[200]; } Result;

static long double ld(const void *p) { long double v = 0; memcpy(&v, p, 10); return v; }

static int compare(const Cpu *c, Result *res) {
    static const char *names[] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
    const Reg *r[] = {&c->a, &c->c, &c->d, &c->bx, &c->sp, &c->bp, &c->si, &c->di};
    char msg[200] = "";
    for (int i = 0; i < 8 && !*msg; i++)
        if (r[i]->e != g_out.r[i])
            snprintf(msg, sizeof msg, "%s: original %08x, lifted %08x", names[i], g_out.r[i], r[i]->e);
    if (!*msg && memcmp(c->x, g_out.xmm, 128)) snprintf(msg, sizeof msg, "xmm registers");
    u16 sw, tags;
    memcpy(&sw, g_out.fsave + 4, 2);
    memcpy(&tags, g_out.fsave + 8, 2);
    u32 top = (sw >> 11) & 7;
    /* the lifted code may have turned the registers (x87_rotate): take that back out of top */
    u32 lifted_top = (c->top - c->rot) & 7;
    if (!*msg && top != lifted_top) snprintf(msg, sizeof msg, "x87 depth: original top %u, lifted %u", top, lifted_top);
    for (int i = 0; i < 8 && !*msg; i++) {
        if (((tags >> (2 * ((top + i) & 7))) & 3) == 3) continue; /* empty */
        long double o = ld(g_out.fsave + 28 + 10 * i), l = c->st[(c->top + i) & 7];
        if (o == l || (isnan(o) && isnan(l))) continue;
        double rel = (double)(fabsl(o - l) / fmaxl(fabsl(o), 1e-30L));
        if (rel > res->max_rel) res->max_rel = rel;
        snprintf(msg, sizeof msg, "st(%d): original %.21Lg, lifted %.21Lg", i, o, l);
    }
    for (int i = 0; i < nregions && !*msg; i++) {
        u8 *now = (u8 *)(uintptr_t)regions[i].addr;
        if (!memcmp(now, regions[i].result, regions[i].size)) continue;
        u32 k = 0;
        while (now[k] == regions[i].result[k]) k++;
        k &= ~3u;
        snprintf(msg, sizeof msg, "memory %08x: original %08x, lifted %08x", regions[i].addr + k,
                 *(u32 *)(regions[i].result + k), *(u32 *)(now + k));
    }
    if (*msg && getenv("VERBOSE")) {
        fprintf(stderr, "differs: %s\n  in: eax %08x ecx %08x edx %08x ebx %08x esp %08x ebp %08x esi %08x edi %08x\n", msg,
                g_in.r[0], g_in.r[1], g_in.r[2], g_in.r[3], g_in.r[4], g_in.r[5], g_in.r[6], g_in.r[7]);
        for (int i = 0, n = 0; i < nregions; i++)
            for (u32 k = 0; k < regions[i].size && n < 12; k += 4) {
                u32 o = *(u32 *)(regions[i].result + k), l = *(u32 *)(uintptr_t)(regions[i].addr + k);
                if (o != l) { n++; fprintf(stderr, "  %08x: init %08x original %08x lifted %08x\n", regions[i].addr + k,
                                             *(u32 *)(regions[i].init + k), o, l); }
            }
    }
    if (*msg && !*res->first) strcpy(res->first, msg);
    return !*msg;
}

static void on_fault(int sig) { siglongjmp(escape, sig == SIGALRM ? 3 : 1); }

static void test_function(const Entry *e, Result *res) {
    static u8 altstack[1 << 16];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack};
    sigaltstack(&ss, 0);
    struct sigaction sa = {.sa_handler = on_fault, .sa_flags = SA_ONSTACK | SA_NODEFER};
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGALRM};
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, 0);

    for (volatile int s = 0; s < SEEDS; s++) {
        prepare(e->addr, s);
        reset();
        g_target = e->addr;
        if (sigsetjmp(escape, 1)) { __asm__("fninit; cld"); alarm(0); res->orig_fault++; continue; }
        alarm(1);
        run_orig();
        alarm(0);
        for (int i = 0; i < nregions; i++) {
            writable(regions[i].result, regions[i].size, 1);
            memcpy(regions[i].result, (void *)(uintptr_t)regions[i].addr, regions[i].size);
            writable(regions[i].result, regions[i].size, 0);
        }

        reset();
        static Cpu c;
        memset(&c, 0, sizeof c);
        Reg *r[] = {&c.a, &c.c, &c.d, &c.bx, &c.sp, &c.bp, &c.si, &c.di};
        for (int i = 0; i < 8; i++) r[i]->e = g_in.r[i];
        memcpy(c.x, g_in.xmm, 128);
        c.fcw = 0x37f;
        int why = sigsetjmp(escape, 1);
        if (why) {
            __asm__("fninit; cld"); alarm(0);
            res->ran++; res->differ++;
            if (!*res->first) {
                if (why == 2) snprintf(res->first, sizeof res->first, "lifted: %s %08x", trap_why, trap_addr);
                else snprintf(res->first, sizeof res->first, "lifted code %s", why == 3 ? "timed out" : "faulted");
            }
            continue;
        }
        alarm(2);
        e->fn(&c);
        alarm(0);
        res->ran++;
        if (compare(&c, res)) res->same++; else res->differ++;
    }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: difftest BINARY results.tsv\n"); return 1; }
    load_game(argv[1]);
    map_fixed(DATA_ADDR, DATA_SIZE); add_region(DATA_ADDR, DATA_SIZE);
    map_fixed(STACK_ADDR, STACK_SIZE); add_region(STACK_ADDR, STACK_SIZE);
    FILE *out = fopen(argv[2], "w");
    Result *res = mmap(0, sizeof *res, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    unsigned roots = 0, ok = 0, bad = 0, untested = 0, crashed = 0;
    unsigned long long runs = 0, same = 0;
    for (unsigned i = 0; i < g_count; i++) {
        if (!g_table[i].root) continue;
        const char *only = getenv("ONLY"); /* hex address of a single root to test */
        if (only && strtoul(only, 0, 16) != g_table[i].addr) continue;
        roots++;
        memset(res, 0, sizeof *res);
        fflush(out);
        pid_t pid = fork();
        if (!pid) { test_function(&g_table[i], res); _exit(0); }
        int status;
        waitpid(pid, &status, 0);
        const char *verdict;
        if (!WIFEXITED(status)) { verdict = "crash"; crashed++; }
        else if (res->differ) { verdict = "differ"; bad++; }
        else if (res->same) { verdict = "ok"; ok++; }
        else { verdict = "untested"; untested++; }
        runs += res->ran; same += res->same;
        fprintf(out, "%08x\t%s\t%d\t%d\t%d\t%.3g\t%s\n", g_table[i].addr, verdict,
                res->same, res->differ, res->orig_fault, res->max_rel, res->first);
    }
    printf("test roots: %u\n  identical on every completed run: %u\n  different: %u\n"
           "  original never completed: %u\n  harness crashed: %u\n"
           "completed runs: %llu, identical: %llu\n", roots, ok, bad, untested, crashed, runs, same);
    return 0;
}
