/* The platform on Linux: the Linux build and the ARM64 build under qemu. */
#define _GNU_SOURCE
#include <errno.h>
#include <execinfo.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "runtime.h"

int guest_map(u32 addr, u32 size) {
    if (mmap(GPTR(addr), size, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0) != MAP_FAILED) return 0;
    return errno == EEXIST ? 1 : -1;
}
/* WINDOW_AT=address: the guest memory lies there, in a base set at run time, as
   on the Switch. */
const char *platform_start(const char *game) {
#ifndef GUEST_BASE
    const char *at = getenv("WINDOW_AT");
    if (at) g_base = strtoull(at, 0, 0);
#endif
    return game;
}
void platform_thread(int index) { (void)index; }
void platform_backtrace(void) {
    void *frames[64];
    print_guest_frames(frames, backtrace(frames, 64));
}
/* On SIGTERM (the time limit) every thread prints its call chain. */
static void on_dump(int sig) {
    (void)sig;
    platform_backtrace();
}
static void on_term(int sig) {
    (void)sig;
    fflush(stdout);
    fprintf(stderr, "time limit: main thread, then the others\n");
    platform_backtrace();
    profile_save();
    dump_threads(SIGUSR2);
    _exit(124);
}
static void on_fault(int sig, siginfo_t *info, void *context) {
    (void)context;
    Cpu *c = current_cpu;
    die(c, "signal %d at host address %p (guest eax %08x ecx %08x edx %08x)", sig,
        info->si_addr, c ? c->a.e : 0, c ? c->c.e : 0, c ? c->d.e : 0);
}
void platform_signals(void) {
    static u8 altstack[1 << 16];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack};
    sigaltstack(&ss, 0);
    struct sigaction sa = {.sa_sigaction = on_fault, .sa_flags = SA_ONSTACK | SA_SIGINFO};
    int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE};
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, 0);
    signal(SIGUSR2, on_dump);
    signal(SIGTERM, on_term);
}
