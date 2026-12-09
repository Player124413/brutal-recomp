/* Shared libraries (FMOD Ex and Event, lifted with lifter.py --shared): load the
   segments at their fixed guest address, apply the relocations, bind the imports
   (to the exports of other modules or to the host runtime), run the constructors.
   The game's own imports of FMOD_* functions then reach the real FMOD code.
   Without the generated code (build/fmod) nothing here does anything. */
#define _GNU_SOURCE
#include <elf.h>
#include <string.h>
#include "runtime.h"

#define MODULE(p) \
    extern const Entry g_table_##p[] __attribute__((weak)); \
    extern const unsigned g_count_##p __attribute__((weak)); \
    extern const char *const g_imports_##p[] __attribute__((weak)); \
    extern const ModuleExport g_exports_##p[] __attribute__((weak)); \
    extern const unsigned g_init_##p[] __attribute__((weak));
MODULE(fmodex)
MODULE(fmodevent)

typedef struct {
    const char *name, *path;
    const Entry *table; const unsigned *count; const char *const *imports;
    const ModuleExport *exports; const unsigned *init;
    u32 base;
    int loaded;
    unsigned nexports, nimports;
    Import *host;  /* per import: a host function */
    u32 *bound;    /* or the guest address of an export */
} Mod;
#define M(p, file, at) {#p, "lib/" file, g_table_##p, &g_count_##p, g_imports_##p, g_exports_##p, g_init_##p, at, 0, 0, 0, 0, 0}
static Mod mods[] = {
    M(fmodex, "libfmodex-4.42.16.so", 0x0a000000u),
    M(fmodevent, "libfmodevent-4.42.16.so", 0x0a200000u),
};
enum { MODS = sizeof mods / sizeof *mods, IMPORT_SHIFT = 12 }; /* import numbers: (module + 1) << 12 | index */

u32 module_export(const char *name) {
    for (unsigned k = 0; k < MODS; k++) {
        Mod *m = &mods[k];
        if (!m->loaded) continue;
        unsigned lo = 0, hi = m->nexports;
        while (lo < hi) { /* the exports are sorted */
            unsigned mid = (lo + hi) / 2;
            int d = strcmp(name, m->exports[mid].name);
            if (!d) return m->exports[mid].addr;
            if (d < 0) hi = mid; else lo = mid + 1;
        }
    }
    return 0;
}

int module_table(unsigned i, const Entry **table, unsigned *count) {
    if (i >= MODS) return 0;
    *table = mods[i].loaded ? mods[i].table : 0;
    *count = mods[i].loaded ? *mods[i].count : 0;
    return 1;
}

const char *module_import_name(unsigned n) {
    unsigned k = (n >> IMPORT_SHIFT) - 1;
    return k < MODS && mods[k].loaded ? mods[k].imports[n & 0xfff] : "?";
}

/* an import of a module, called through its lifted PLT entry */
void module_import(Cpu *c, unsigned n) {
    Mod *m = &mods[(n >> IMPORT_SHIFT) - 1];
    unsigned i = n & 0xfff;
    if (m->bound[i]) { guest_indirect(c, m->bound[i]); return; } /* the callee pops its return address */
    if (!m->host[i]) die(c, "unimplemented import of %s: %s (return %08x)", m->name, m->imports[i], rd32(c->sp.e));
    m->host[i](c);
    c->sp.e += 4;
}

static const u8 *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    *size = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *data = malloc(*size);
    if (!data || fread(data, 1, *size, f) != *size) { perror(path); exit(1); }
    fclose(f);
    return data;
}

/* data the C library owns: the guest sees its address, and reads a stream handle there */
static u32 libc_data(const char *name) {
    static struct { const char *name; u32 where, value; } data[] = {{"stdin", 0, 1}, {"stdout", 0, 2}, {"stderr", 0, 3}};
    for (unsigned i = 0; i < 3; i++)
        if (!strcmp(name, data[i].name)) {
            if (!data[i].where) { data[i].where = heap_alloc(16, 16); wr32(data[i].where, data[i].value); }
            return data[i].where;
        }
    return 0;
}

static unsigned unresolved;
static u32 symbol(Mod *m, const Elf32_Sym *s, const char *name) {
    if (s->st_shndx != SHN_UNDEF) return m->base + s->st_value;
    u32 a = module_export(name);
    if (a) return a;
    if ((a = libc_data(name))) return a;
    Import fn = find_import(name);
    if (fn) return fake_function(name, fn);
    if (ELF32_ST_BIND(s->st_info) == STB_WEAK) return 0;
    /* data of libstdc++ and so on (type information, vtables) which the code only points at */
    unresolved++;
    if (getenv("TRACE")) fprintf(stderr, "%s: no definition of %s\n", m->name, name);
    static u32 scratch, left;
    if (left < 64) { scratch = heap_alloc(16384, 16); memset(host_ptr(scratch), 0, 16384); left = 16384; }
    a = scratch;
    scratch += 64; left -= 64;
    return a;
}

static void load_module(Mod *m) {
    if (!m->table || !m->count) return;
    size_t size;
    const u8 *file = read_file(m->path, &size);
    if (!file) { fprintf(stderr, "%s: not found, its functions stay silent\n", m->path); return; }
    const Elf32_Ehdr *eh = (const void *)file;
    const Elf32_Phdr *ph = (const void *)(file + eh->e_phoff);
    const Elf32_Shdr *sh = (const void *)(file + eh->e_shoff);
    const char *shnames = (const char *)file + sh[eh->e_shstrndx].sh_offset;
    u32 mapped_to = 0;
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        u32 lo = m->base + (ph[i].p_vaddr & ~0xfffu), hi = m->base + ((ph[i].p_vaddr + ph[i].p_memsz + 0xfff) & ~0xfffu);
        if (lo < mapped_to) lo = mapped_to;
        if (hi > lo && guest_map(lo, hi - lo)) { fprintf(stderr, "%s: cannot map %08x..%08x\n", m->path, lo, hi); exit(1); }
        mapped_to = hi;
        memcpy(host_ptr(m->base + ph[i].p_vaddr), file + ph[i].p_offset, ph[i].p_filesz);
    }
    for (m->nexports = 0; m->exports[m->nexports].name; m->nexports++) {}
    for (m->nimports = 0; m->imports[m->nimports]; m->nimports++) {}
    m->loaded = 1; /* its own exports are visible from here on */
    unresolved = 0;
    for (int i = 0; i < eh->e_shnum; i++) {
        const char *name = shnames + sh[i].sh_name;
        if (strcmp(name, ".rel.dyn") && strcmp(name, ".rel.plt")) continue;
        const Elf32_Rel *rel = (const void *)(file + sh[i].sh_offset);
        const Elf32_Shdr *symsec = &sh[sh[i].sh_link];
        const Elf32_Sym *sym = (const void *)(file + symsec->sh_offset);
        const char *str = (const char *)file + sh[symsec->sh_link].sh_offset;
        for (unsigned k = 0; k < sh[i].sh_size / sizeof *rel; k++) {
            u32 at = m->base + rel[k].r_offset;
            const Elf32_Sym *s = &sym[ELF32_R_SYM(rel[k].r_info)];
            switch (ELF32_R_TYPE(rel[k].r_info)) {
            case R_386_RELATIVE: wr32(at, rd32(at) + m->base); break;
            case R_386_32: wr32(at, symbol(m, s, str + s->st_name) + rd32(at)); break;
            case R_386_GLOB_DAT: case R_386_JMP_SLOT: wr32(at, symbol(m, s, str + s->st_name)); break;
            default: fprintf(stderr, "%s: unknown relocation %u\n", m->path, ELF32_R_TYPE(rel[k].r_info)); exit(1);
            }
        }
    }
    /* the PLT entries of the lifted code call these numbers */
    m->host = calloc(m->nimports, sizeof *m->host);
    m->bound = calloc(m->nimports, sizeof *m->bound);
    unsigned missing = 0;
    for (unsigned i = 0; i < m->nimports; i++) {
        m->bound[i] = module_export(m->imports[i]);
        if (!m->bound[i] && !(m->host[i] = find_import(m->imports[i]))) {
            if (!missing++) fprintf(stderr, "%s: imports not implemented:", m->name);
            fprintf(stderr, " %s", m->imports[i]);
        }
    }
    if (missing) fprintf(stderr, "\n");
    fprintf(stderr, "%s: %u functions at %08x, %u imports (%u missing), %u data symbols not found\n", m->name, *m->count,
            m->base, m->nimports, missing, unresolved);
}

static int sound_loaded;
void modules_load(void) {
    if (getenv("NOSOUND") && strcmp(getenv("NOSOUND"), "0")) { fprintf(stderr, "NOSOUND: the FMOD libraries are not loaded\n"); return; }
    for (unsigned k = 0; k < MODS; k++) load_module(&mods[k]);
    sound_loaded = 1;
}
/* for the replaced BinkFMODAudio_DF (lifter.py): without FMOD the videos have no sound */
int sound_libraries(void) { return sound_loaded; }

/* the constructors of every module, in order */
void modules_init(Cpu *c) {
    for (unsigned k = 0; k < MODS; k++) {
        if (!mods[k].loaded) continue;
        for (const unsigned *f = mods[k].init; *f; f++) {
            if (getenv("TRACE")) fprintf(stderr, "%s: constructor %08x\n", mods[k].name, *f);
            call_guest(c, *f, 0, 0);
        }
    }
}
