/* pthread, semaphores and the SDL synchronisation functions on host threads.
   A guest object (pthread_mutex_t, sem_t, ...) holds the index of a host object
   in its first word and a magic in the second; zeroed memory, as left by static
   initialisers, is created on first use. Memory ordering of plain guest accesses
   is not addressed here (x86 order on ARM64 is an open risk). */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "guest_jmp.h"
#include "runtime.h"

#define MAGIC 0x48f057c1u
enum kind { MUTEX = 1, COND, SEM };
typedef struct { enum kind kind; union { pthread_mutex_t mutex; pthread_cond_t cond; sem_t sem; } u; } Object;
static Object *objects[1 << 16];
static u32 nobjects = 1;
static pthread_mutex_t table_lock = PTHREAD_MUTEX_INITIALIZER;

static Object *object(Cpu *c, u32 g, enum kind kind, int recursive, u32 value) {
    /* the usual case without a lock (the game locks thousands of times a frame): an entry of the table never
       changes once its number has been written into the guest object */
    if (__atomic_load_n((u32 *)host_ptr(g + 4), __ATOMIC_ACQUIRE) == MAGIC) { /* written after the number */
        u32 i = rd32(g);
        if (i && i < __atomic_load_n(&nobjects, __ATOMIC_ACQUIRE) && objects[i]->kind == kind) return objects[i];
    }
    pthread_mutex_lock(&table_lock);
    Object *o;
    if (rd32(g + 4) == MAGIC && rd32(g) < nobjects && objects[rd32(g)]->kind == kind) o = objects[rd32(g)];
    else {
        if (nobjects == 1 << 16) die(c, "out of synchronisation objects");
        o = calloc(1, sizeof *o);
        o->kind = kind;
        if (kind == MUTEX) {
            pthread_mutexattr_t a;
            pthread_mutexattr_init(&a);
            if (recursive) pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
            pthread_mutex_init(&o->u.mutex, &a);
        } else if (kind == COND) pthread_cond_init(&o->u.cond, 0);
        else sem_init(&o->u.sem, 0, value);
        u32 i = nobjects;
        objects[i] = o;
        __atomic_store_n(&nobjects, i + 1, __ATOMIC_RELEASE);
        wr32(g, i);
        __atomic_store_n((u32 *)host_ptr(g + 4), MAGIC, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&table_lock);
    return o;
}
/* glibc's static recursive initialiser sets __kind (offset 12) to 1 */
#define MUTEXAT(g) (&object(c, g, MUTEX, rd32((g) + 12) == 1, 0)->u.mutex)
#define CONDAT(g) (&object(c, g, COND, 0, 0)->u.cond)
#define SEMAT(g) (&object(c, g, SEM, 0, 0)->u.sem)
static struct timespec abstime(u32 g) { struct timespec t = {(s32)rd32(g), (s32)rd32(g + 4)}; return t; }
static int past(const struct timespec *at) { /* on the realtime clock */
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return now.tv_sec > at->tv_sec || (now.tv_sec == at->tv_sec && now.tv_nsec >= at->tv_nsec);
}

/* STATS: where the render thread waits. Every blocking import notes its time and the guest function that
   called it; frame_stats() prints the biggest ones every ten seconds. */
static pthread_t render_thread;
static int render_known;
static pthread_mutex_t wait_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { const char *what; u32 caller; unsigned long long ns, calls; } waits[96];
void wait_note(Cpu *c, const char *what, unsigned long long start) {
    unsigned long long ns = time_ns() - start;
    if (ns < 50000) return; /* locks are taken thousands of times a frame, only the long waits matter */
    if (!render_known || !pthread_equal(pthread_self(), render_thread)) return;
    u32 caller = rd32(c->sp.e);
    pthread_mutex_lock(&wait_lock);
    int i = 0;
    while (i < 96 && waits[i].what && (waits[i].what != what || waits[i].caller != caller)) i++;
    if (i < 96) { waits[i].what = what; waits[i].caller = caller; waits[i].ns += ns; waits[i].calls++; }
    pthread_mutex_unlock(&wait_lock);
}
void wait_report(unsigned frames) {
    if (!render_known) { render_thread = pthread_self(); render_known = 1; return; }
    pthread_mutex_lock(&wait_lock);
    for (int n = 0; n < 6; n++) {
        int best = -1;
        for (int i = 0; i < 96; i++)
            if (waits[i].what && (best < 0 || waits[i].ns > waits[best].ns)) best = i;
        if (best < 0 || waits[best].ns < 100000ull * frames) break; /* under 0.1 ms per frame */
        fprintf(stderr, "wait: %s from %08x: %.2f ms per frame, %.1f calls\n", waits[best].what, waits[best].caller,
                waits[best].ns * 1e-6 / frames, (double)waits[best].calls / frames);
        waits[best].ns = 0; waits[best].calls = 0;
    }
    memset(waits, 0, sizeof waits);
    pthread_mutex_unlock(&wait_lock);
}
static void forget(u32 g) { wr32(g + 4, 0); } /* host objects are not reclaimed */

IMP(pthread_mutexattr_init) { wr32(A(0), 0); RET(0); }
IMP(pthread_mutexattr_settype) { wr32(A(0), A(1)); RET(0); }
IMP(pthread_mutex_init) {
    memset(P(0), 0, 24);
    object(c, A(0), MUTEX, A(1) && rd32(A(1)) == 1, 0);
    RET(0);
}
IMP(pthread_mutex_destroy) { forget(A(0)); RET(0); }
IMP(pthread_mutex_lock) { unsigned long long t0 = time_ns(); RET(pthread_mutex_lock(MUTEXAT(A(0)))); wait_note(c, "mutex_lock", t0); }
IMP(pthread_mutex_unlock) { RET(pthread_mutex_unlock(MUTEXAT(A(0)))); }
IMP(pthread_mutex_trylock) { RET(pthread_mutex_trylock(MUTEXAT(A(0))) ? 16 : 0); }
IMP(pthread_mutex_timedlock) {
    unsigned long long t0 = time_ns();
    pthread_mutex_t *m = MUTEXAT(A(0));
    struct timespec t = abstime(A(1));
    while (pthread_mutex_trylock(m)) {
        if (past(&t)) { RET(110 /* ETIMEDOUT */); wait_note(c, "mutex_timedlock", t0); return; }
        usleep(500);
    }
    RET(0);
    wait_note(c, "mutex_timedlock", t0);
}
IMP(pthread_condattr_init) { wr32(A(0), 0); RET(0); }
IMP(pthread_cond_init) { memset(P(0), 0, 48); CONDAT(A(0)); RET(0); }
IMP(pthread_cond_destroy) { forget(A(0)); RET(0); }
IMP(pthread_cond_signal) { RET(pthread_cond_signal(CONDAT(A(0)))); }
IMP(pthread_cond_broadcast) { RET(pthread_cond_broadcast(CONDAT(A(0)))); }
IMP(pthread_cond_wait) { unsigned long long t0 = time_ns(); RET(pthread_cond_wait(CONDAT(A(0)), MUTEXAT(A(1)))); wait_note(c, "cond_wait", t0); }
IMP(pthread_cond_timedwait) {
    struct timespec t = abstime(A(2));
    unsigned long long t0 = time_ns();
    RET(pthread_cond_timedwait(CONDAT(A(0)), MUTEXAT(A(1)), &t) ? 110 : 0);
    wait_note(c, "cond_timedwait", t0);
}
static void sem_result(Cpu *c, int r) {
    if (r) set_guest_errno(guest_errno_of(errno));
    RET(r);
}
IMP(sem_init) { memset(P(0), 0, 16); object(c, A(0), SEM, 0, A(2)); RET(0); }
IMP(sem_destroy) { forget(A(0)); RET(0); }
IMP(sem_post) { sem_result(c, sem_post(SEMAT(A(0)))); }
IMP(sem_wait) { unsigned long long t0 = time_ns(); sem_result(c, sem_wait(SEMAT(A(0)))); wait_note(c, "sem_wait", t0); }
IMP(sem_trywait) { sem_result(c, sem_trywait(SEMAT(A(0)))); }
IMP(sem_timedwait) { struct timespec t = abstime(A(1)); unsigned long long t0 = time_ns(); sem_result(c, sem_timedwait(SEMAT(A(0)), &t)); wait_note(c, "sem_timedwait", t0); }

/* ---- threads ---- */
#define THREADS 128
typedef struct { pthread_t host; u32 fn, arg, result, stack; int used; volatile int done; jmp_buf exit; Cpu cpu; } Thread;
static Thread threads[THREADS];
static __thread Thread *self;

static void *run_thread(void *p) {
    Thread *t = p;
    self = t;
    current_cpu = &t->cpu;
    platform_thread(t - threads + 1); /* 0 is the thread of main() */
    if (getenv("STATS")) fprintf(stderr, "thread %d: entry %08x\n", (int)(t - threads + 1), t->fn);
    if (!_setjmp(t->exit)) t->result = call_guest(&t->cpu, t->fn, 1, &t->arg);
    __atomic_store_n(&t->done, 1, __ATOMIC_RELEASE);
    return 0;
}
void dump_threads(int sig) {
    for (int i = 0; i < THREADS; i++) {
        if (!threads[i].used) continue;
        fprintf(stderr, "thread %d (entry %08x): ", i + 2, threads[i].fn);
        if (!pthread_kill(threads[i].host, sig)) usleep(300000);
    }
}
/* i386 pthread_attr_t is opaque to the game: word 0 stack size, word 1 detached */
IMP(pthread_attr_init) { memset(P(0), 0, 36); RET(0); }
IMP(pthread_attr_destroy) { RET(0); }
IMP(pthread_attr_setstacksize) { wr32(A(0), A(1)); RET(0); }
IMP(pthread_attr_setdetachstate) { wr32(A(0) + 4, A(1)); RET(0); }
IMP(pthread_attr_setschedparam) { RET(0); }
IMP(pthread_create) {
    u32 attr = A(1), size = attr ? rd32(attr) : 0;
    if (size < 0x100000) size = 0x100000;
    pthread_mutex_lock(&table_lock);
    int i = 0;
    while (i < THREADS && threads[i].used) i++;
    if (i < THREADS) threads[i].used = 1;
    pthread_mutex_unlock(&table_lock);
    if (i == THREADS) die(c, "too many threads");
    Thread *t = &threads[i];
    t->fn = A(2); t->arg = A(3); t->done = 0;
    t->stack = heap_alloc(size, 4096);
    if (!t->stack) die(c, "no memory for a thread stack");
    guest_context(&t->cpu, t->stack + size);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 8 << 20); /* lifted code recurses on the host stack */
    if (attr && rd32(attr + 4)) pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    wr32(A(0), i + 2);
    if (getenv("TRACE")) fprintf(stderr, "thread %d starts at %08x\n", i + 2, t->fn);
    int r = pthread_create(&t->host, &a, run_thread, t);
    if (r) die(c, "pthread_create failed: %d", r);
    RET(0);
}
static Thread *by_id(Cpu *c, u32 id) {
    if (id < 2 || id >= THREADS + 2 || !threads[id - 2].used) die(c, "unknown thread %u", id);
    return &threads[id - 2];
}
static void joined(Cpu *c, Thread *t) {
    if (A(1)) wr32(A(1), t->result);
    heap_free(t->stack);
    t->used = 0;
}
IMP(pthread_join) { unsigned long long t0 = time_ns(); Thread *t = by_id(c, A(0)); pthread_join(t->host, 0); joined(c, t); RET(0); wait_note(c, "join", t0); }
IMP(pthread_tryjoin_np) {
    Thread *t = by_id(c, A(0));
    if (!__atomic_load_n(&t->done, __ATOMIC_ACQUIRE)) { RET(16 /* EBUSY */); return; }
    pthread_join(t->host, 0); joined(c, t); RET(0);
}
IMP(pthread_timedjoin_np) {
    Thread *t = by_id(c, A(0)); struct timespec at = abstime(A(2));
    while (!__atomic_load_n(&t->done, __ATOMIC_ACQUIRE)) {
        if (past(&at)) { RET(110 /* ETIMEDOUT */); return; }
        usleep(1000);
    }
    pthread_join(t->host, 0); joined(c, t); RET(0);
}
IMP(pthread_detach) { pthread_detach(by_id(c, A(0))->host); RET(0); }
IMP(pthread_exit) { if (!self) die(c, "pthread_exit on the main thread"); self->result = A(0); _longjmp(self->exit, 1); }
IMP(pthread_cancel) { die(c, "pthread_cancel is not supported"); }
IMP(pthread_self) { RET(self ? (u32)(self - threads) + 2 : 1); }
IMP(pthread_getschedparam) { wr32(A(1), 0); wr32(A(2), 0); RET(0); }
IMP(pthread_setschedparam) { RET(0); }
IMP(pthread_setaffinity_np) { RET(0); }
IMP(sched_get_priority_max) { RET(0); }
IMP(sched_get_priority_min) { RET(0); }
IMP(pthread_yield) { unsigned long long t0 = time_ns(); sched_yield(); RET(0); wait_note(c, "yield", t0); }
IMP(nanosleep) { struct timespec t = abstime(A(0)); unsigned long long t0 = time_ns(); RET(nanosleep(&t, 0)); wait_note(c, "nanosleep", t0); }
IMP(sleep) { RET(sleep(A(0))); }

static u32 keys;
static __thread u32 values[1024];
IMP(pthread_key_create) { wr32(A(0), __atomic_add_fetch(&keys, 1, __ATOMIC_SEQ_CST) % 1024); RET(0); }
IMP(pthread_getspecific) { RET(values[A(0) % 1024]); }
IMP(pthread_setspecific) { values[A(0) % 1024] = A(1); RET(0); }

/* ---- SDL ---- */
static u32 sdl_object(Cpu *c, enum kind kind, u32 value) {
    u32 g = heap_alloc(48, 16);
    memset(host_ptr(g), 0, 48);
    object(c, g, kind, 1, value);
    return g;
}
IMP(SDL_CreateMutex) { RET(sdl_object(c, MUTEX, 0)); }
IMP(SDL_CreateCond) { RET(sdl_object(c, COND, 0)); }
IMP(SDL_CreateSemaphore) { RET(sdl_object(c, SEM, A(0))); }
IMP(SDL_DestroyMutex) { forget(A(0)); heap_free(A(0)); }
IMP(SDL_DestroyCond) { forget(A(0)); heap_free(A(0)); }
IMP(SDL_DestroySemaphore) { forget(A(0)); heap_free(A(0)); }
IMP(SDL_LockMutex) { RET(pthread_mutex_lock(MUTEXAT(A(0))) ? -1 : 0); }
IMP(SDL_TryLockMutex) { RET(pthread_mutex_trylock(MUTEXAT(A(0))) ? 1 : 0); }
IMP(SDL_UnlockMutex) { RET(pthread_mutex_unlock(MUTEXAT(A(0))) ? -1 : 0); }
IMP(SDL_CondSignal) { RET(pthread_cond_signal(CONDAT(A(0)))); }
IMP(SDL_CondBroadcast) { RET(pthread_cond_broadcast(CONDAT(A(0)))); }
IMP(SDL_CondWait) { RET(pthread_cond_wait(CONDAT(A(0)), MUTEXAT(A(1)))); }
IMP(SDL_SemPost) { RET(sem_post(SEMAT(A(0)))); }
IMP(SDL_SemWaitTimeout) {
    sem_t *s = SEMAT(A(0));
    u32 ms = A(1);
    int r;
    if (ms == ~0u) r = sem_wait(s);
    else {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        u64 ns = t.tv_nsec + (u64)ms * 1000000;
        t.tv_sec += ns / 1000000000; t.tv_nsec = ns % 1000000000;
        r = sem_timedwait(s, &t);
    }
    RET(r ? 1 : 0);
}
IMP(SDL_GetTicks) {
    static struct timespec start;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!start.tv_sec) start = t;
    RET((t.tv_sec - start.tv_sec) * 1000 + (t.tv_nsec - start.tv_nsec) / 1000000);
}
