/* PROFILE=s: from second s on, sample the program counter every millisecond of
   CPU time and write the samples to ../profile.bin when the run is ended.
   lift/run/profile.py reads them. (perf is not available everywhere.) */
#define _GNU_SOURCE
#include <pthread.h>
#include <signal.h>
#include <sys/time.h>
#include <ucontext.h>
#include <unistd.h>
#include "runtime.h"

enum { SAMPLES = 1 << 21 };
static u64 samples[SAMPLES];
static unsigned count;

static void sample(int sig, siginfo_t *info, void *context) {
    ucontext_t *u = context;
    unsigned i = __atomic_fetch_add(&count, 1, __ATOMIC_RELAXED);
    if (i >= SAMPLES) return;
#ifdef __x86_64__
    samples[i] = u->uc_mcontext.gregs[REG_RIP];
#else
    samples[i] = u->uc_mcontext.pc;
#endif
}
static void *later(void *arg) {
    sleep(atoi(arg));
    struct sigaction a = {.sa_sigaction = sample, .sa_flags = SA_SIGINFO | SA_RESTART};
    sigaction(SIGPROF, &a, 0);
    struct itimerval every = {{0, 1000}, {0, 1000}};
    setitimer(ITIMER_PROF, &every, 0);
    fprintf(stderr, "profiling\n");
    return 0;
}
__attribute__((constructor)) static void start(void) {
    pthread_t t;
    if (getenv("PROFILE")) pthread_create(&t, 0, later, getenv("PROFILE"));
}
void profile_save(void) {
    struct itimerval off = {{0, 0}, {0, 0}};
    if (!getenv("PROFILE")) return;
    setitimer(ITIMER_PROF, &off, 0);
    FILE *f = fopen("../profile.bin", "wb");
    if (!f) return;
    fwrite(samples, sizeof *samples, count < SAMPLES ? count : SAMPLES, f);
    fclose(f);
}
