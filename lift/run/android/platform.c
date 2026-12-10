/* The platform layer for Android: the guest's 4 GB window, the threads, the fault
   reports, the log, and what the device is like.

   The window lies at a fixed address in the 64 bit address space (GUEST_BASE,
   0x2000000000), as on the Switch: the lifted code addresses guest memory as
   base + 32 bit address. Nothing is committed up front; guest_map() maps as the
   game asks (heap.c, imports_mman.c), so the resident size follows what the game
   really uses, not what the guest address space looks like. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>
#include <unwind.h>
#include <android/log.h>
#include "config.h"
#include "runtime.h"

#define TAG "brutal"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

AndroidConfig android_config;

/* ---- the guest window ---- */
static int map_at(void *want, size_t size, int fixed) {
    int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (fixed ? MAP_FIXED_NOREPLACE : 0);
    void *got = mmap(want, size, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (got == MAP_FAILED) return errno == EEXIST ? 1 : -1;
    if (got != want) { /* the kernel picked another address: not usable for the guest */
        munmap(got, size);
        return -1;
    }
    return 0;
}
int guest_map(u32 addr, u32 size) {
    void *want = (void *)(uintptr_t)(g_base + (uintptr_t)addr);
    int r = map_at(want, size, 1); /* the fast and exact way, Android 10 and later */
    if (r >= 0) return r;
    return map_at(want, size, 0);
}

/* ---- the device ---- */
static long max_freq_of(int core) {
    char path[96];
    snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", core);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    long khz = 0;
    if (fscanf(f, "%ld", &khz) != 1) khz = 0;
    fclose(f);
    return khz;
}
int android_core_count(void) {
    static int n;
    if (!n) {
        n = (int)sysconf(_SC_NPROCESSORS_ONLN);
        if (n <= 0) n = 1;
        if (n > 16) n = 16;
    }
    return n;
}
long android_max_frequency(int core) {
    static long cache[16];
    if (core < 0 || core >= 16) return 0;
    if (!cache[core]) cache[core] = max_freq_of(core);
    return cache[core];
}
int android_fastest_core(void) {
    static int fastest = -1;
    if (fastest >= 0) return fastest;
    int n = android_core_count();
    long best = 0;
    fastest = n - 1;
    for (int i = 0; i < n; i++) {
        long f = android_max_frequency(i);
        if (f > best) { best = f; fastest = i; }
    }
    /* no cpufreq nodes (some kernels hide them): the last core is the big one on
       almost every phone */
    if (!best) fastest = n > 1 ? n - 1 : 0;
    return fastest;
}
unsigned long long android_memory_mb(void) {
    static unsigned long long mb;
    if (mb) return mb;
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof line, f)) {
            unsigned long long kb;
            if (sscanf(line, "MemTotal: %llu kB", &kb) == 1) { mb = kb / 1024; break; }
        }
        fclose(f);
    }
    return mb ? mb : 4096;
}
const char *android_device_name(void) {
    static char name[128];
    if (name[0]) return name;
    FILE *f = fopen("/proc/device-tree/model", "r");
    if (f) {
        size_t n = fread(name, 1, sizeof name - 1, f);
        name[n] = 0;
        while (n && (name[n - 1] == '\n' || name[n - 1] == '\0' || name[n - 1] == ' ')) name[--n] = 0;
        fclose(f);
    }
    if (!name[0]) snprintf(name, sizeof name, "Android device, %d cores", android_core_count());
    return name;
}
int android_device_tier(void) {
    static int tier = -1;
    if (tier >= 0) return tier;
    int cores = android_core_count();
    long khz = android_max_frequency(android_fastest_core());
    unsigned long long mb = android_memory_mb();
    /* the game is CPU bound in its GL calls (docs/stand.md), so the clock and the
       number of fast cores decide, not the GPU */
    if (cores >= 8 && khz >= 1800000 && mb >= 5000) tier = 2;
    else if (cores >= 6 && mb >= 3500) tier = 1;
    else tier = 0;
    return tier;
}

/* ---- threads ---- */
static void name_thread(const char *name) {
    prctl(PR_SET_NAME, name, 0, 0, 0);
}
static void pin_to(int core) {
    if (core < 0 || core >= android_core_count()) return;
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(core, &set);
    /* the kernel may refuse: that is not something the game should see */
    sched_setaffinity(0, sizeof set, &set);
}
void platform_thread(int index) {
    int n = android_core_count();
    int fast = android_fastest_core();
    if (index < 0) {
        name_thread("brutal-gl");
        pin_to(fast);
        return;
    }
    if (index == 0) {
        name_thread("brutal-main");
        pin_to(fast);
        return;
    }
    char name[16];
    snprintf(name, sizeof name, "brutal-%d", index);
    name_thread(name);
    if (n >= 8) {
        /* big cores are the last three on most 8 core phones; keep each thread on one */
        int big = fast - (index % 3);
        pin_to(big >= 0 ? big : fast);
    } else if (n >= 6) {
        pin_to(index % 2 ? fast : fast - 1);
    } else {
        pin_to(index % n);
    }
}

/* ---- start ---- */
/* A small door for the switches that are not in the launcher: every line of
   files/gl_env.txt that looks like NAME=VALUE is put into the environment before
   the game starts. It is how LIBGL_FB (gl4es), NOFLUSH, GLCACHE or RES are tried
   on a phone without a rebuild:

       adb shell run-as dev.brutal.recomp ...
       or: Android/data/dev.brutal.recomp/files/gl_env.txt

   The file lives next to the game, so a file manager can write it. */
static void read_env_file(void) {
    if (!android_config.root[0]) return;
    char path[640];
    snprintf(path, sizeof path, "%s/gl_env.txt", android_config.root);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == 0) continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = 0;
        char *value = eq + 1;
        size_t n = strlen(value);
        while (n && (value[n - 1] == '\n' || value[n - 1] == '\r' || value[n - 1] == ' ')) value[--n] = 0;
        if (!*p) continue;
        setenv(p, value, 1);
        LOGI("env: %s=%s", p, value);
    }
    fclose(f);
}

static void redirect_log(void) {
    if (!android_config.log[0]) return;
    int fd = open(android_config.log, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return;
    dup2(fd, 1);
    dup2(fd, 2);
    close(fd);
    setvbuf(stdout, 0, _IOLBF, 0);
    setvbuf(stderr, 0, _IOLBF, 0);
}
const char *platform_start(const char *game) {
    redirect_log();
    /* android/window.c installs the SDL overrides in host_setup() only when this is
       set: the same runtime files are also built for the desktop, where they must
       not touch SDL */
    setenv("ANDROID", "1", 1);
    if (android_config.root[0] && chdir(android_config.root)) LOGI("chdir %s failed", android_config.root);
    if (android_config.res[0]) setenv("RES", android_config.res, 1);
    setenv("GLTHREAD", android_config.gl_thread ? "1" : "0", 1);
    if (android_config.no_flush) setenv("NOFLUSH", "1", 1);
    if (android_config.stats) setenv("STATS", "1", 1);
    if (android_config.fps_overlay) setenv("FPS", "1", 1);
    if (android_config.cache[0]) setenv("SHADERCACHE", android_config.cache, 1);
    read_env_file(); /* last, so that gl_env.txt wins over the launcher's switches */
    LOGI("device: %s, %d cores, fastest %ld kHz, %llu MB, tier %d", android_device_name(), android_core_count(),
         android_max_frequency(android_fastest_core()), android_memory_mb(), android_device_tier());
    LOGI("picture: %s in a %dx%d window at %d Hz", android_config.res, android_config.display_w,
         android_config.display_h, android_config.refresh);
    return android_config.bin[0] ? android_config.bin : game;
}

/* ---- faults ---- */
typedef struct { void *frames[64]; int n; } Frames;
static _Unwind_Reason_Code unwind_one(struct _Unwind_Context *ctx, void *arg) {
    Frames *f = arg;
    void *pc = (void *)_Unwind_GetIP(ctx);
    if (pc && f->n < 64) f->frames[f->n++] = pc;
    return f->n == 64 ? _URC_END_OF_STACK : _URC_NO_REASON;
}
void platform_backtrace(void) {
    Frames f = {{0}, 0};
    _Unwind_Backtrace(unwind_one, &f);
    print_guest_frames(f.frames, f.n);
}
static void on_fault(int sig, siginfo_t *info, void *context) {
    (void)context;
    Cpu *c = current_cpu;
    LOGE("fault: signal %d at %p (guest eax %08x esp %08x)", sig, info ? info->si_addr : 0, c ? c->a.e : 0,
         c ? c->sp.e : 0);
    die(c, "signal %d at host address %p (guest eax %08x ecx %08x edx %08x)", sig, info ? info->si_addr : 0,
        c ? c->a.e : 0, c ? c->c.e : 0, c ? c->d.e : 0);
}
void platform_signals(void) {
    /* the alt stack is a fixed size: SIGSTKSZ is not a constant on newer bionic */
    static u8 altstack[65536];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack};
    sigaltstack(&ss, 0);
    struct sigaction sa = {.sa_sigaction = on_fault, .sa_flags = SA_ONSTACK | SA_SIGINFO};
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE};
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, 0);
}

/* profile.c is not part of this build: its sampler is for a PC with ucontext, and
   the one place that saves a profile is posix.c, which this file replaces. The
   Switch build keeps its own empty one for the same reason. */
void profile_save(void) {}

/* ---- the ten second report ---- */
void platform_report(void) {
    static double last_cpu;
    static struct timespec last;
    struct timespec now, cpu;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (!last.tv_sec) { last = now; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu); last_cpu = cpu.tv_sec + cpu.tv_nsec * 1e-9; return; }
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &cpu)) return;
    double used = cpu.tv_sec + cpu.tv_nsec * 1e-9;
    double wall = now.tv_sec - last.tv_sec + (now.tv_nsec - last.tv_nsec) * 1e-9;
    /* > 1.0 means several cores at once: the GL thread and the render thread */
    LOGI("cpu: %.0f%% of one core over %.1f s", wall > 0 ? (used - last_cpu) / wall * 100 : 0, wall);
    last = now;
    last_cpu = used;
}
