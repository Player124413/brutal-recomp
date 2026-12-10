/* Loader for the lifted game: map the image, apply relocations, set up TLS and
   stack, run the static constructors and main. Unimplemented imports abort with
   their name, so the runtime grows as the game gets further. */
#define _GNU_SOURCE
#include <elf.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include "runtime.h"

#define HEAP_ADDR 0x10000000u
#define HEAP_SIZE 0x50000000u
#define STACK_ADDR 0x60000000u
#define STACK_SIZE 0x01000000u
#define RET_ADDR 0x11111110u

#ifndef GUEST_BASE
uintptr_t g_base;
#endif
static Cpu main_cpu;
__thread Cpu *current_cpu;
static u32 tls_size, tls_image, tls_filesz;

static struct { const char *name; Import fn; } registry[8192];
static unsigned registered;
void register_import(const char *name, Import fn) {
    if (registered == sizeof registry / sizeof *registry) abort();
    registry[registered].name = name; registry[registered++].fn = fn;
}
static Import *imports;
__attribute__((weak)) void host_setup(void) {}
void override_import(const char *name, Import fn) {
    for (unsigned k = 0; k < registered; k++)
        if (!strcmp(name, registry[k].name)) { registry[k].fn = fn; return; }
    register_import(name, fn);
}
Import find_import(const char *name) {
    for (unsigned k = 0; k < registered; k++)
        if (!strcmp(name, registry[k].name)) return registry[k].fn;
    return 0;
}
#define FAKE_ADDR 0x00100000u /* nothing is mapped there */
static struct { char *name; Import fn; } fakes[8192];
static unsigned nfakes;
u32 fake_function(const char *name, Import fn) {
    for (unsigned i = 0; i < nfakes; i++)
        if (fakes[i].fn == fn && !strcmp(fakes[i].name, name)) return FAKE_ADDR + 4 * i;
    if (nfakes == sizeof fakes / sizeof *fakes) die(0, "too many fake functions");
    fakes[nfakes].name = strdup(name); fakes[nfakes].fn = fn;
    return FAKE_ADDR + 4 * nfakes++;
}
static const char *trace;

/* The host call stack mirrors the guest one: each host frame inside a lifted
   function names a guest function. */
void print_guest_frames(void *const *frames, int n) {
    fprintf(stderr, "guest call chain:");
    for (int i = 0; i < n; i++) {
        uintptr_t pc = (uintptr_t)frames[i] - 1, best = 0;
        u32 guest = 0;
        for (unsigned k = 0; k < g_count; k++) {
            uintptr_t f = (uintptr_t)g_table[k].fn;
            if (f <= pc && f > best) { best = f; guest = g_table[k].addr; }
        }
        const Entry *t;
        unsigned n_entries;
        for (unsigned m = 0; module_table(m, &t, &n_entries); m++)
            for (unsigned k = 0; k < n_entries; k++) {
                uintptr_t f = (uintptr_t)t[k].fn;
                if (f <= pc && f > best) { best = f; guest = t[k].addr; }
            }
        /* the lifted code is linked before the host code */
        if (best && pc - best < 0x40000 && pc < (uintptr_t)&register_import) fprintf(stderr, " %08x", guest);
    }
    fprintf(stderr, "\n");
}
_Noreturn void die(Cpu *c, const char *format, ...) {
    va_list a;
    fflush(stdout);
    va_start(a, format); vfprintf(stderr, format, a); va_end(a);
    fprintf(stderr, "\n");
    if (c) fprintf(stderr, "guest esp %08x\n", c->sp.e);
    platform_backtrace();
    fflush(stderr);
    _exit(3);
}

_Noreturn void bad_host_pointer(const void *p) { die(current_cpu, "host pointer %p given to the game", p); }

/* TRACE_AT=s: trace only the 20000 calls following second s. */
static void trace_window(void) {
    static time_t start;
    static long at = -1, left = 20000;
    if (at < 0) { const char *s = getenv("TRACE_AT"); at = s ? atol(s) : 0; start = time(0); }
    if (at && time(0) - start >= at) trace = __atomic_sub_fetch(&left, 1, __ATOMIC_RELAXED) > 0 ? "window" : 0;
}
static u32 *bound; /* imports which the lifted FMOD libraries provide: guest addresses */
void guest_import(Cpu *c, unsigned n) {
    trace_window();
    if (n >= 0x1000) {
        if (trace) fprintf(stderr, "import %s from %08x\n", module_import_name(n), rd32(c->sp.e));
        module_import(c, n);
        return;
    }
    if (trace) fprintf(stderr, "import %s from %08x\n", g_imports[n], rd32(c->sp.e));
    if (bound[n]) {
        static int log_fmod = -1;
        if (log_fmod < 0) log_fmod = getenv("FMODLOG") != 0;
        if (log_fmod) { /* FMOD errors, with the guest caller */
            u32 from = rd32(c->sp.e), arg0 = rd32(c->sp.e + 4);
            guest_indirect(c, bound[n]);
            if (c->a.e && g_imports[n][0] == '_') fprintf(stderr, "FMOD %s (%08x, this %08x) -> %u\n", g_imports[n], from, arg0, c->a.e);
            return;
        }
        guest_indirect(c, bound[n]);
        return;
    }
    if (!imports[n]) die(c, "unimplemented import: %s (return %08x)", g_imports[n], rd32(c->sp.e));
    imports[n](c);
    c->sp.e += 4;
}
/* Every virtual call goes through here: a hash table over the function table. */
enum { SLOT_BITS = 18, SLOTS = 1 << SLOT_BITS };
static const Entry *slots[SLOTS];
static unsigned slot_of(u32 a) { return a * 0x9E3779B1u >> (32 - SLOT_BITS); }
static void index_functions(void) {
    const Entry *t = g_table;
    unsigned n = g_count, m = 0, total = 0;
    for (;;) {
        if ((total += n) > SLOTS / 2) abort();
        for (unsigned k = 0; k < n; k++) {
            unsigned i = slot_of(t[k].addr);
            while (slots[i]) i = (i + 1) & (SLOTS - 1);
            slots[i] = &t[k];
        }
        if (!module_table(m++, &t, &n)) break;
    }
}
static const Entry *find(u32 a) {
    for (unsigned i = slot_of(a); slots[i]; i = (i + 1) & (SLOTS - 1))
        if (slots[i]->addr == a) return slots[i];
    return 0;
}
void guest_indirect(Cpu *c, u32 target) {
    u32 f = (target - FAKE_ADDR) / 4;
    if (target >= FAKE_ADDR && f < nfakes) {
        if (trace) fprintf(stderr, "call %s from %08x\n", fakes[f].name, rd32(c->sp.e));
        fakes[f].fn(c);
        c->sp.e += 4;
        return;
    }
    const Entry *e = find(target);
    if (!e) {
        fprintf(stderr, "guest registers: eax %08x ebx %08x ecx %08x edx %08x\n"
                        "                 esi %08x edi %08x ebp %08x esp %08x\n",
                c->a.e, c->bx.e, c->c.e, c->d.e,
                c->si.e, c->di.e, c->bp.e, c->sp.e);
        die(c, "indirect call to unknown target %08x (return %08x)", target, rd32(c->sp.e));
    }
    e->fn(c);
}
void guest_trap(Cpu *c, u32 addr) { die(c, "trap at %08x", addr); }
void guest_rdtsc(Cpu *c) { static u64 t; t += 1000; c->a.e = (u32)t; c->d.e = (u32)(t >> 32); }
/* A plain processor: x87, SSE and SSE2, no MMX, so that libraries which choose
   code paths take the simplest ones. */
void guest_cpuid(Cpu *c) {
    u32 leaf = c->a.e;
    c->a.e = c->bx.e = c->c.e = c->d.e = 0;
    if (leaf == 0) { c->a.e = 1; c->bx.e = 0x756e6547; c->d.e = 0x49656e69; c->c.e = 0x6c65746e; }
    else if (leaf == 1) { c->a.e = 0x6f0; c->bx.e = 0x00010800; c->d.e = 1 | 1 << 4 | 1 << 8 | 1 << 15 | 1 << 24 | 1 << 25 | 1 << 26; }
}

u32 call_guest(Cpu *c, u32 fn, int n, const u32 *args) {
    u32 sp = c->sp.e;
    c->sp.e = (c->sp.e - 4 * n) & ~15u;
    for (int i = 0; i < n; i++) wr32(c->sp.e + 4 * i, args[i]);
    push32(c, RET_ADDR);
    guest_indirect(c, fn);
    c->sp.e = sp;
    return c->a.e;
}

/* i386 TLS: the block lies below the thread pointer, which points to itself. */
void guest_context(Cpu *c, u32 stack_top) {
    u32 block = heap_alloc(tls_size + 64, 64);
    memset(host_ptr(block), 0, tls_size + 64);
    u32 tp = block + tls_size;
    memcpy(host_ptr(block), host_ptr(tls_image), tls_filesz);
    wr32(tp, tp);
    memset(c, 0, sizeof *c);
    c->sp.e = (stack_top - 0x1000) & ~15u;
    c->fcw = 0x37f;
    c->gs = tp;
}

/* ___tls_get_addr (general dynamic model, argument in eax: {module, offset}); the program is module 1 */
IMP(___tls_get_addr) { c->a.e = c->gs - tls_size + rd32(c->a.e + 4); }

static void map_fixed(u32 addr, u32 size) {
    if (guest_map(addr, size)) { fprintf(stderr, "cannot map %08x..%08x\n", addr, addr + size); exit(1); }
}
/* the whole file, in host memory */
static const u8 *load(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f || fseek(f, 0, SEEK_END)) { perror(path); exit(1); }
    *size = ftell(f);
    u8 *data = malloc(*size);
    if (!data || fseek(f, 0, SEEK_SET) || fread(data, 1, *size, f) != *size) { perror(path); exit(1); }
    fclose(f);
    return data;
}

/* GAMELANG=de (en, fr, it, de, es, ja, or deDE ...): the language of a new profile, in
   place of "language" in Data/Config/Buddha.cfg. The game sets sg_SystemLanguage once,
   only while it is unset (6), so a value put there first wins. A profile that exists
   keeps its own language (options menu). */
static void set_language(const u8 *file, const Elf32_Ehdr *eh, const Elf32_Shdr *sh) {
    static const char codes[][3] = {"en", "fr", "it", "de", "es", "ja"};
    const char *want = getenv("GAMELANG");
    if (!want || !*want) return;
    int lang = -1;
    for (int i = 0; i < 6; i++)
        if (!strncasecmp(want, codes[i], 2)) lang = i;
    for (int i = 0; lang >= 0 && i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB) continue;
        const Elf32_Sym *sym = (const void *)(file + sh[i].sh_offset);
        const char *str = (const char *)file + sh[sh[i].sh_link].sh_offset;
        for (unsigned k = 0; k < sh[i].sh_size / sizeof *sym; k++)
            if (!strcmp(str + sym[k].st_name, "_ZL17sg_SystemLanguage")) {
                wr32(sym[k].st_value, (u32)lang);
                printf("language %s\n", codes[lang]);
                return;
            }
    }
    fprintf(stderr, "GAMELANG=%s: not set\n", want);
}

int main(int argc, char **argv) {
    const char *path = platform_start(argc > 1 ? argv[1] : "game/Buddha.bin.x86");
    trace = getenv("TRACE");
    size_t file_size;
    const u8 *file = load(path, &file_size);
    const Elf32_Ehdr *eh = (const void *)file;
    const Elf32_Phdr *ph = (const void *)(file + eh->e_phoff);
    const Elf32_Shdr *sh = (const void *)(file + eh->e_shoff);
    const char *shnames = (const char *)file + sh[eh->e_shstrndx].sh_offset;

    u32 mapped_to = 0;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == PT_TLS) {
            u32 align = ph[i].p_align ? ph[i].p_align : 4;
            tls_size = (ph[i].p_memsz + align - 1) & ~(align - 1);
            tls_image = ph[i].p_vaddr; tls_filesz = ph[i].p_filesz;
        }
        if (ph[i].p_type != PT_LOAD) continue;
        u32 lo = ph[i].p_vaddr & ~0xfffu, hi = (ph[i].p_vaddr + ph[i].p_memsz + 0xfff) & ~0xfffu;
        if (lo < mapped_to) lo = mapped_to;
        if (hi > lo) map_fixed(lo, hi - lo);
        mapped_to = hi;
        memcpy(host_ptr(ph[i].p_vaddr), file + ph[i].p_offset, ph[i].p_filesz);
    }
    map_fixed(STACK_ADDR, STACK_SIZE);
    heap_init(HEAP_ADDR, HEAP_SIZE);

    u32 init_array = 0, init_size = 0;
    for (int i = 0; i < eh->e_shnum; i++) {
        if (!strcmp(shnames + sh[i].sh_name, ".init_array")) { init_array = sh[i].sh_addr; init_size = sh[i].sh_size; }
        if (strcmp(shnames + sh[i].sh_name, ".rel.dyn")) continue;
        const Elf32_Rel *rel = (const void *)(file + sh[i].sh_offset);
        const Elf32_Shdr *symsec = &sh[sh[i].sh_link];
        const Elf32_Sym *sym = (const void *)(file + symsec->sh_offset);
        const char *str = (const char *)file + sh[symsec->sh_link].sh_offset;
        for (unsigned k = 0; k < sh[i].sh_size / sizeof *rel; k++) {
            const Elf32_Sym *s = &sym[ELF32_R_SYM(rel[k].r_info)];
            switch (ELF32_R_TYPE(rel[k].r_info)) {
            case R_386_GLOB_DAT: wr32(rel[k].r_offset, s->st_value); break;
            case R_386_TLS_TPOFF: wr32(rel[k].r_offset, s->st_value - tls_size); break;
            case R_386_COPY: /* data owned by libc/libstdc++: zero except the following */
                if (!strncmp(str + s->st_name, "_ZTI", 4)) { /* std::type_info: vtable, name */
                    const char *type = str + s->st_name + 4;
                    u32 name = heap_alloc(strlen(type) + 1, 16);
                    strcpy((char *)host_ptr(name), type);
                    wr32(rel[k].r_offset + 4, name);
                    if (!strcmp(type, "PKc")) wr32(rel[k].r_offset + 8, 1); /* pointer to const */
                }
                if (!strcmp(str + s->st_name, "stdin")) wr32(rel[k].r_offset, 1);
                if (!strcmp(str + s->st_name, "stdout")) wr32(rel[k].r_offset, 2);
                if (!strcmp(str + s->st_name, "stderr")) wr32(rel[k].r_offset, 3);
                break;
            default: fprintf(stderr, "unknown relocation\n"); return 1;
            }
        }
    }

    unsigned count = 0;
    while (g_imports[count]) count++;
    host_setup();
    modules_load();
    index_functions();
    imports = calloc(count, sizeof *imports);
    bound = calloc(count, sizeof *bound);
    unsigned resolved = 0, from_modules = 0;
    for (unsigned i = 0; i < count; i++) {
        if ((bound[i] = module_export(g_imports[i]))) { from_modules++; resolved++; }
        else if ((imports[i] = find_import(g_imports[i]))) resolved++;
        else if (getenv("LISTMISSING")) printf("missing import: %s\n", g_imports[i]);
    }

    platform_signals();

    Cpu *c = current_cpu = &main_cpu;
    guest_context(c, STACK_ADDR + STACK_SIZE);

    /* program name, argv, envp in guest memory */
    u32 name = heap_alloc(64, 16);
    strcpy((char *)host_ptr(name), "./Buddha.bin.x86");
    u32 gargv = heap_alloc(16, 16);
    wr32(gargv, name); wr32(gargv + 4, 0); wr32(gargv + 8, 0);
    u32 args[3] = {1, gargv, gargv + 8};

    printf("%u functions, %u of %u imports implemented (%u from lifted libraries), %u constructors\n",
           g_count, resolved, count, from_modules, init_size / 4);
    modules_init(c);
    for (u32 i = 0; i < init_size / 4; i++) {
        u32 fn = rd32(init_array + 4 * i);
        if (trace) fprintf(stderr, "constructor %u: %08x\n", i, fn);
        call_guest(c, fn, 3, args);
    }
    printf("constructors done\n");
    set_language(file, eh, sh);
    fflush(stdout);
    u32 entry = 0;
    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB) continue;
        const Elf32_Sym *sym = (const void *)(file + sh[i].sh_offset);
        const char *str = (const char *)file + sh[sh[i].sh_link].sh_offset;
        for (unsigned k = 0; k < sh[i].sh_size / sizeof *sym; k++)
            if (!strcmp(str + sym[k].st_name, "main")) entry = sym[k].st_value;
    }
    if (!entry) { fprintf(stderr, "no main\n"); return 1; }
    printf("main at %08x\n", entry);
    fflush(stdout);
    u32 result = call_guest(c, entry, 3, args);
    printf("main returned %u\n", result);
    return 0;
}
