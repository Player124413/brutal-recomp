/* The platform on the Switch. The game's 4 GB are a window reserved anywhere in
   the address space (g_base); its pages are heap memory mapped there. All files
   lie in sdmc:/switch/brutal, the log goes to log.txt in that folder. */
#include <malloc.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <switch.h>
#include "runtime.h"

#define FOLDER "sdmc:/switch/brutal"

/* Reports and leaves. The process is ended outright: with threads running and
   heap pages mapped into the window, returning to the loader is not safe. */
static void clocks_back(void);
static _Noreturn void leave(const char *message) {
    if (message) fprintf(stderr, "%s\n", message);
    clocks_back();
    fflush(stdout);
    fflush(stderr);
    fsync(fileno(stderr));
    fsdevCommitDevice("sdmc");
    svcExitProcess();
}
void __wrap_exit(int status) { fprintf(stderr, "exit %d\n", status); leave(0); }
void __wrap__exit(int status) { fprintf(stderr, "_exit %d\n", status); leave(0); }

int guest_map(u32 addr, u32 size) {
    void *pages = memalign(0x1000, size);
    if (!pages) { fprintf(stderr, "out of memory: %u KB at %08x\n", size >> 10, addr); return -1; }
    memset(pages, 0, size);
    u64 to = g_base + addr;
    Handle self = envGetOwnProcessHandle();
    Result r = svcMapProcessCodeMemory(self, to, (u64)pages, size);
    if (R_SUCCEEDED(r)) r = svcSetProcessMemoryPermission(self, to, size, Perm_Rw);
    if (R_FAILED(r)) fprintf(stderr, "mapping %08x (%u KB) failed: %x\n", addr, size >> 10, r);
    return R_FAILED(r) ? -1 : 0;
}

/* lines NAME=value of env.txt become environment variables (STATS, PRESS, ...) */
static void settings(void) {
    setenv("WINDOW", "1", 1);
    setenv("STATS", "1", 1);
    setenv("FPS", "1", 1); /* env.txt: FPS=0 hides it */
    setenv("GLTHREAD", "1", 1); /* gl/thread.c; env.txt: GLTHREAD=0 switches it off */
    FILE *f = fopen("env.txt", "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *value = strchr(line, '=');
        if (line[0] == '#' || !value) continue;
        *value++ = 0;
        setenv(line, value, 1);
        fprintf(stderr, "set %s=%s\n", line, value);
    }
    fclose(f);
}
/* handheld mode clocks the CPU at 1020 MHz and the GPU at 307 MHz; ask for the docked values */
static const struct { PcvModule module; PcvModuleId id; u32 hz; const char *name; } want[] = {
    {PcvModule_CpuBus, PcvModuleId_CpuBus, 1785000000u, "cpu"},
    {PcvModule_GPU, PcvModuleId_GPU, 768000000u, "gpu"},
    {PcvModule_EMC, PcvModuleId_EMC, 1600000000u, "memory"},
};
static u32 clock_was[3];
/* the system does not take the clocks back when the program ends: leave them as they were found */
static void clocks_back(void) {
    for (unsigned i = 0; i < sizeof want / sizeof *want; i++) {
        ClkrstSession s;
        if (!clock_was[i] || R_FAILED(clkrstOpenSession(&s, want[i].id, 3))) continue;
        clkrstSetClockRate(&s, clock_was[i]);
        clkrstCloseSession(&s);
        clock_was[i] = 0;
    }
}
static void clocks(void) {
    if (R_FAILED(clkrstInitialize())) { fprintf(stderr, "clocks: no clkrst service\n"); return; }
    for (unsigned i = 0; i < sizeof want / sizeof *want; i++) {
        ClkrstSession s;
        u32 before = 0, after = 0;
        if (R_FAILED(clkrstOpenSession(&s, want[i].id, 3))) { fprintf(stderr, "clocks: %s: no session\n", want[i].name); continue; }
        clkrstGetClockRate(&s, &before);
        clock_was[i] = before;
        Result r = clkrstSetClockRate(&s, want[i].hz);
        clkrstGetClockRate(&s, &after);
        fprintf(stderr, "clocks: %s %u -> %u MHz (result %#x)\n", want[i].name, before / 1000000, after / 1000000, r);
        clkrstCloseSession(&s);
    }
    fflush(stderr); fsync(fileno(stderr));
}
static Handle handles[16]; /* real thread handles for the profiler, index as given to platform_thread */
static void profile_start(void);
const char *platform_start(const char *game) {
    (void)game;
    if (chdir(FOLDER)) leave("no folder " FOLDER);
    freopen("log.txt", "w", stderr);
    freopen("stdout.txt", "w", stdout);
    setvbuf(stderr, 0, _IOLBF, 0);
    setvbuf(stdout, 0, _IOLBF, 0);
    settings();
    clocks();
    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    fprintf(stderr, "memory: %lu MB for the process, %lu MB in use; applet type %d\n", total >> 20, used >> 20,
            (int)appletGetAppletType());
    fflush(stderr); fsync(fileno(stderr));
    if (appletGetAppletType() != AppletType_Application)
        fprintf(stderr, "warning: not started as an application, there will not be enough memory\n"
                        "(hold R while starting any game to open the homebrew menu)\n");
    if (envGetOwnProcessHandle() == INVALID_HANDLE) leave("the loader gave no process handle");
    virtmemLock();
    void *window = virtmemFindAslr(0x100000000ull, 0x1000);
    VirtmemReservation *held = window ? virtmemAddReservation(window, 0x100000000ull) : 0;
    virtmemUnlock();
    if (!held) leave("no room for a 4 GB window");
    g_base = (uintptr_t)window;
    fprintf(stderr, "guest window at %p, module at %p\n", window, (void *)platform_start);
    platform_thread(0); /* the thread of main(): needs CORES from env.txt */
    if (threadGetSelf()) handles[0] = threadGetSelf()->handle; /* the render thread, slot 0 for the profiler */
    profile_start(); /* needs env.txt, which settings() has read */
    return "Buddha.bin.x86";
}

/* Spread the guest threads over the three cores, at the priority which the
   kernel preempts. index 0 is the thread of main(), the guest threads follow. */
void platform_thread(int index) {
    if (index > 0 && index < 14 && threadGetSelf()) handles[index + 1] = threadGetSelf()->handle;
    /* CORES in env.txt: 0 (default, as before) guest thread i on core i % 3 and the main thread on core 0, so the
       first worker shares core 0 with the render thread; 1 the render thread alone on core 0, the workers on
       1 and 2; 2 no fixed cores, the kernel decides. (core 3 belongs to the system) */
    static int mode = -1;
    if (mode < 0) { mode = getenv("CORES") ? atoi(getenv("CORES")) : 0; fprintf(stderr, "threads: CORES=%d\n", mode); }
    if (index < 0) { /* the GL thread (GLTHREAD=1): core 1, next to the render thread on core 0 */
        if (threadGetSelf()) handles[15] = threadGetSelf()->handle;
        if (mode != 2) svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1 << 1);
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3b);
        return;
    }
    if (mode == 2) svcSetThreadCoreMask(CUR_THREAD_HANDLE, -1, 7);
    else if (mode == 1) { int core = index == 0 ? 0 : 1 + (index - 1) % 2; svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1 << core); }
    else svcSetThreadCoreMask(CUR_THREAD_HANDLE, index ? (index - 1) % 3 : 0, 7);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3b);
}

/* STATS: the share of a core which every thread used since the last report. Numbers as given to
   platform_thread (0 the thread of main(), "thread n: entry" in the log names the others), gl the GL thread. */
void platform_report(void) {
    static u64 before[16], then;
    u64 now = armGetSystemTick();
    char line[400];
    int n = 0;
    for (int i = 0; i < 16; i++) {
        if (!handles[i]) continue;
        u64 ticks = 0;
        if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, handles[i], TickCountInfo_Total)) &&
            R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCountDeprecated, handles[i], TickCountInfo_Total))) continue;
        if (then && ticks > before[i] && n < 360) {
            double share = (double)(ticks - before[i]) * 100 / (double)(now - then);
            if (share >= 0.5) {
                if (i == 15) n += snprintf(line + n, sizeof line - n, " gl %.0f %%", share);
                else n += snprintf(line + n, sizeof line - n, " %d %.0f %%", i ? i - 1 : 0, share);
            }
        }
        before[i] = ticks;
    }
    if (n) fprintf(stderr, "cpu:%s\n", line);
    then = now;
}

/* Frame pointer chain: [fp] is the caller's fp, [fp+8] the return address. */
static void walk(uintptr_t pc, uintptr_t lr, uintptr_t fp) {
    void *frames[64];
    int n = 0;
    if (pc) frames[n++] = (void *)(pc + 1);
    if (lr) frames[n++] = (void *)lr;
    while (n < 64 && fp && !(fp & 7)) {
        MemoryInfo info;
        u32 page;
        if (R_FAILED(svcQueryMemory(&info, &page, fp)) || !(info.perm & Perm_R)) break;
        const uintptr_t *f = (const uintptr_t *)fp;
        frames[n++] = (void *)f[1];
        if (f[0] <= fp) break;
        fp = f[0];
    }
    print_guest_frames(frames, n);
}
void platform_backtrace(void) { walk(0, 0, (uintptr_t)__builtin_frame_address(0)); }
void platform_signals(void) {}
/* PROFILE=s (env.txt): from second s on, pause a game thread every 2 ms, read its program counter and keep it.
   profile.bin (the main thread, which renders) and profile-others.bin (the rest) are rewritten every 15 s, as
   addresses relative to the start of the module: lift/run/profile.py reads them with the .elf. */
extern char __start__;
enum { SAMPLES = 1 << 20 };
static u64 main_pcs[SAMPLES], other_pcs[SAMPLES], main_lrs[SAMPLES]; /* main_lrs: where the function at the pc returns to */
static unsigned main_count, other_count;
static void profile_write(void) {
    FILE *f = fopen("profile.bin", "wb");
    if (f) { fwrite(main_pcs, 8, main_count, f); fclose(f); }
    f = fopen("profile-lr.bin", "wb");
    if (f) { fwrite(main_lrs, 8, main_count, f); fclose(f); }
    f = fopen("profile-others.bin", "wb");
    if (f) { fwrite(other_pcs, 8, other_count, f); fclose(f); }
    fprintf(stderr, "profile: %u samples of the main thread, %u of the others\n", main_count, other_count);
    fflush(stderr); fsync(fileno(stderr));
}
static void *sampler(void *seconds) {
    static ThreadContext ctx;
    fprintf(stderr, "profile: sampler thread running, waiting %s s\n", (char *)seconds);
    fflush(stderr); fsync(fileno(stderr));
    svcSleepThread(atoi(seconds) * 1000000000ll);
    fprintf(stderr, "profiling, main thread handle %#x\n", handles[0]);
    u64 next = armGetSystemTick() + armGetSystemTickFreq() * 15;
    for (unsigned round = 0;; round++) {
        /* every fourth sample is one of the other threads */
        int i = round % 4 ? 0 : 1 + (round / 4) % 15; /* slot 1 is free: the main thread called platform_thread(0) first */
        if (handles[i] && R_SUCCEEDED(svcSetThreadActivity(handles[i], ThreadActivity_Paused))) {
            Result r = 1;
            for (int tries = 0; tries < 50 && R_FAILED(r); tries++) r = svcGetThreadContext3(&ctx, handles[i]);
            svcSetThreadActivity(handles[i], ThreadActivity_Runnable);
            if (R_SUCCEEDED(r)) {
                u64 pc = ctx.pc.x - (u64)&__start__;
                if (!i && main_count < SAMPLES) { main_lrs[main_count] = ctx.lr - (u64)&__start__; main_pcs[main_count++] = pc; }
                if (i && other_count < SAMPLES) other_pcs[other_count++] = pc;
            }
        }
        if (armGetSystemTick() >= next) { profile_write(); next += armGetSystemTickFreq() * 15; }
        svcSleepThread(2000000);
    }
    return 0;
}
void profile_save(void) {}
static void profile_start(void) {
    static pthread_t t;
    if (!getenv("PROFILE")) return;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 1 << 20);
    int r = pthread_create(&t, &a, sampler, getenv("PROFILE"));
    fprintf(stderr, "profile: start of the sampler thread: %d\n", r);
    fflush(stderr); fsync(fileno(stderr));
}

alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof __nx_exception_stack;
u32 __nx_exception_ignoredebug = 1;
void __libnx_exception_handler(ThreadExceptionDump *e) {
    Cpu *c = current_cpu;
    uintptr_t base = (uintptr_t)platform_start;
    fprintf(stderr, "exception %x: pc %lx lr %lx address %lx (platform_start at %lx, window %lx)\n", e->error_desc,
            e->pc.x, e->lr.x, e->far.x, base, (unsigned long)g_base);
    if (c) fprintf(stderr, "guest eax %08x ecx %08x edx %08x esp %08x\n", c->a.e, c->c.e, c->d.e, c->sp.e);
    walk(e->pc.x, e->lr.x, e->fp.x);
    leave(0);
}

/* The lifted code recurses on the host stack, and the loader's stack is small. */
int game_main(int argc, char **argv);
static void *run(void *unused) {
    (void)unused;
    static char *argv[] = {"brutal", 0};
    game_main(1, argv);
    return 0;
}
int main(void) {
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 16 << 20);
    if (pthread_create(&t, &a, run, 0)) svcExitProcess();
    pthread_join(t, 0);
    leave("the game returned");
}
