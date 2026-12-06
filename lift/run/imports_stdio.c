/* stdio, files and directories. Guest FILE and DIR handles are table indices;
   1..3 are stdin, stdout, stderr (see the copy relocations in main.c). */
#define _GNU_SOURCE
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "runtime.h"

#define HANDLES 512
static FILE *files[HANDLES];
static DIR *dirs[HANDLES];

static FILE *stream(Cpu *c, u32 h) {
    if (h == 1) return stdin;
    if (h == 2) return stdout;
    if (h == 3) return stderr;
    if (h >= HANDLES || !files[h]) die(c, "bad FILE handle %08x", h);
    return files[h];
}
static int log_files(void) { static int v = -1; if (v < 0) v = getenv("FILES") != 0; return v; }

/* printf with a guest argument list: one host conversion at a time. */
static u32 format(Cpu *c, char *out, size_t cap, const char *f, u32 args) {
    size_t n = 0;
    while (*f) {
        if (*f != '%') { if (n + 1 < cap) out[n] = *f; n++; f++; continue; }
        char spec[48], tmp[4096];
        int k = 0, longs = 0, big = 0;
        spec[k++] = *f++;
        while (*f && strchr("-+ #0123456789.*", *f) && k < 30) {
            if (*f == '*') { k += sprintf(spec + k, "%d", (int)rd32(args)); args += 4; f++; }
            else spec[k++] = *f++;
        }
        while (*f && strchr("hlLzjtq", *f)) {
            if (*f == 'l' || *f == 'q' || *f == 'j') longs += *f == 'l' ? 1 : 2;
            if (*f == 'L') big = 1;
            if (*f == 'h') spec[k++] = 'h';
            f++;
        }
        char t = *f ? *f++ : 0;
        const char *piece = tmp;
        int len;
        if (t == '%') len = snprintf(tmp, sizeof tmp, "%%");
        else if (strchr("diouxXc", t)) {
            if (longs >= 2) { spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = t; spec[k] = 0;
                len = snprintf(tmp, sizeof tmp, spec, (long long)rd64(args)); args += 8; }
            else { spec[k++] = t; spec[k] = 0; len = snprintf(tmp, sizeof tmp, spec, (int)rd32(args)); args += 4; }
        } else if (strchr("fFeEgGaA", t)) {
            double v;
            if (big) { v = (double)rdf80(args); args += 12; } else { v = rdf64(args); args += 8; }
            spec[k++] = t; spec[k] = 0; len = snprintf(tmp, sizeof tmp, spec, v);
        } else if (t == 's') {
            u32 p = rd32(args); args += 4;
            const char *s = p ? (const char *)host_ptr(p) : "(null)";
            spec[k++] = 's'; spec[k] = 0;
            if (k == 2) { piece = s; len = strlen(s); } else len = snprintf(tmp, sizeof tmp, spec, s);
        } else if (t == 'p') { len = snprintf(tmp, sizeof tmp, "0x%x", rd32(args)); args += 4; }
        else die(c, "unsupported printf conversion '%c'", t);
        if (piece == tmp && len >= (int)sizeof tmp) len = sizeof tmp - 1;
        if (n < cap) memcpy(out + n, piece, n + len < cap ? (size_t)len : cap - n);
        n += len;
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return n;
}
static u32 print_to(Cpu *c, FILE *to, const char *f, u32 args) {
    static __thread char buffer[1 << 16];
    u32 n = format(c, buffer, sizeof buffer, f, args);
    fputs(buffer, to);
    fflush(to);
    return n;
}
#define VARARGS(i) (c->sp.e + 4 + 4 * (i))
IMP(printf) { RET(print_to(c, stdout, S(0), VARARGS(1))); }
IMP(__printf_chk) { RET(print_to(c, stdout, S(1), VARARGS(2))); }
IMP(fprintf) { RET(print_to(c, stream(c, A(0)), S(1), VARARGS(2))); }
IMP(sprintf) { RET(format(c, S(0), 0x7fffffff, S(1), VARARGS(2))); }
IMP(snprintf) { RET(format(c, S(0), A(1), S(2), VARARGS(3))); }
IMP(vsprintf) { RET(format(c, S(0), 0x7fffffff, S(1), A(2))); }
IMP(vsnprintf) { RET(format(c, S(0), A(1), S(2), A(3))); }
IMP(puts) { RET(puts(S(0))); }
IMP(fputs) { RET(fputs(S(0), stream(c, A(1)))); }
IMP(fputc) { RET(fputc(A(0), stream(c, A(1)))); }

/* Failures set the guest's errno:
   the game tells a missing save file from an unreadable one. */
static long checked(long r) { if (r < 0) set_guest_errno(guest_errno_of(errno)); return r; }

IMP(fopen) {
    FILE *f = fopen(S(0), S(1));
    if (!f) set_guest_errno(guest_errno_of(errno));
    if (log_files()) fprintf(stderr, "fopen %s %s -> %s\n", S(0), S(1), f ? "ok" : "fail");
    if (!f) { RET(0); return; }
    for (u32 h = 4; h < HANDLES; h++)
        if (!files[h]) { files[h] = f; RET(h); return; }
    die(c, "out of FILE handles");
}
IMP(fclose) { int r = fclose(stream(c, A(0))); files[A(0) % HANDLES] = 0; RET(r); }
IMP(fread) { RET(fread(P(0), A(1), A(2), stream(c, A(3)))); }
IMP(fwrite) { RET(fwrite(P(0), A(1), A(2), stream(c, A(3)))); }
IMP(fseek) { RET(fseek(stream(c, A(0)), (s32)A(1), A(2))); }
IMP(ftell) { RET(ftell(stream(c, A(0)))); }
IMP(rewind) { rewind(stream(c, A(0))); }
IMP(fflush) { RET(A(0) ? fflush(stream(c, A(0))) : fflush(0)); }
IMP(fgets) { RET(fgets(S(0), A(1), stream(c, A(2))) ? A(0) : 0); }
IMP(feof) { RET(feof(stream(c, A(0)))); }
IMP(ferror) { RET(ferror(stream(c, A(0)))); }
IMP(clearerr) { clearerr(stream(c, A(0))); }
IMP(_IO_getc) { RET(getc(stream(c, A(0)))); }
IMP(ungetc) { RET(ungetc(A(0), stream(c, A(1)))); }
IMP(setvbuf) { RET(0); }

/* i386 open flags, translated; the rest (O_LARGEFILE and friends) is dropped. */
static void do_open(Cpu *c) {
    u32 f = A(1);
    int flags = (f & 3) | (f & 0100 ? O_CREAT : 0) | (f & 0200 ? O_EXCL : 0) | (f & 01000 ? O_TRUNC : 0) |
                (f & 02000 ? O_APPEND : 0) | (f & 04000 ? O_NONBLOCK : 0);
    int fd = checked(open(S(0), flags, flags & O_CREAT ? A(2) : 0));
    if (log_files()) fprintf(stderr, "open %s -> %d\n", S(0), fd);
    RET(fd);
}
IMP(open) { do_open(c); }
IMP(__open_2) { do_open(c); }
IMP(close) { RET(close(A(0))); }
IMP(read) { RET(checked(read(A(0), P(1), A(2)))); }
IMP(write) { RET(checked(write(A(0), P(1), A(2)))); }
IMP(lseek) { RET(lseek(A(0), (s32)A(1), A(2))); }
IMP(lseek64) { RET64(lseek(A(0), (s64)(A(1) | (u64)A(2) << 32), A(3))); }
IMP(fsync) { RET(fsync(A(0))); }
IMP(ftruncate) { RET(ftruncate(A(0), (s32)A(1))); }
IMP(mkdir) { RET(checked(mkdir(S(0), A(1)))); }
IMP(rmdir) { RET(checked(rmdir(S(0)))); }
IMP(unlink) { RET(checked(unlink(S(0)))); }
IMP(remove) { RET(checked(remove(S(0)))); }
IMP(rename) { RET(checked(rename(S(0), S(1)))); }
IMP(readlink) {
    if (!strcmp(S(0), "/proc/self/exe")) { /* the game finds its data next to itself */
        char path[4096];
        if (!getcwd(path, sizeof path - 32)) { RET(-1); return; }
        char *from = strchr(path, ':'); /* the Switch names the device, the game does not expect that */
        from = from ? from + 1 : path;
        if (*from && from[strlen(from) - 1] == '/') from[strlen(from) - 1] = 0;
        strcat(from, "/Buddha.bin.x86");
        u32 n = strlen(from);
        if (n > A(2)) n = A(2);
        memcpy(P(1), from, n); RET(n); return;
    }
    RET(readlink(S(0), S(1), A(2)));
}

/* i386 struct stat as used by __xstat version 3 */
static void put_stat(u32 g, const struct stat *s) {
    memset(host_ptr(g), 0, 88);
    wr64(g, s->st_dev); wr32(g + 12, s->st_ino); wr32(g + 16, s->st_mode); wr32(g + 20, s->st_nlink);
    wr32(g + 24, s->st_uid); wr32(g + 28, s->st_gid); wr32(g + 44, s->st_size); wr32(g + 48, s->st_blksize);
    wr32(g + 52, s->st_blocks); wr32(g + 56, s->st_atime); wr32(g + 64, s->st_mtime); wr32(g + 72, s->st_ctime);
}
IMP(__xstat) {
    struct stat s; int r = checked(stat(S(1), &s));
    if (log_files()) fprintf(stderr, "stat %s -> %d\n", S(1), r);
    if (!r) put_stat(A(2), &s);
    RET(r);
}
IMP(__lxstat) { struct stat s; int r = checked(lstat(S(1), &s)); if (!r) put_stat(A(2), &s); RET(r); }
IMP(__fxstat) { struct stat s; int r = checked(fstat(A(1), &s)); if (!r) put_stat(A(2), &s); RET(r); }

IMP(opendir) {
    DIR *d = opendir(S(0));
    if (!d) set_guest_errno(guest_errno_of(errno));
    if (log_files()) fprintf(stderr, "opendir %s -> %s\n", S(0), d ? "ok" : "fail");
    if (!d) { RET(0); return; }
    for (u32 h = 1; h < HANDLES; h++)
        if (!dirs[h]) { dirs[h] = d; RET(h); return; }
    die(c, "out of DIR handles");
}
IMP(readdir) { /* i386 struct dirent: ino, off, reclen, type, name[256] */
    static u32 entry[HANDLES];
    u32 h = A(0) % HANDLES;
    struct dirent *e = readdir(dirs[h]);
    if (!e) { RET(0); return; }
    if (!entry[h]) entry[h] = heap_alloc(268, 16);
    u32 g = entry[h];
    wr32(g, e->d_ino); wr32(g + 4, 0); wr16(g + 8, 268); wr8(g + 10, e->d_type);
    strncpy((char *)host_ptr(g + 11), e->d_name, 255); wr8(g + 266, 0);
    RET(g);
}
IMP(closedir) { u32 h = A(0) % HANDLES; RET(closedir(dirs[h])); dirs[h] = 0; }

/* ---- for the lifted FMOD libraries ---- */
IMP(fileno) { RET(fileno(stream(c, A(0)))); }
IMP(fseeko) { RET(fseek(stream(c, A(0)), (s32)A(1), A(2))); }
IMP(ftello) { RET(ftell(stream(c, A(0)))); }
IMP(__sprintf_chk) { RET(format(c, S(0), A(2), S(3), VARARGS(4))); }
IMP(__vsnprintf_chk) { RET(format(c, S(0), A(1), S(4), A(5))); }

/* scanf with guest pointers, one host conversion at a time. The widths are those of i386:
   int and long 4 bytes, long long 8, float 4, double 8. */
static int scan(Cpu *c, FILE *file, const char *input, const char *f, u32 args) {
    int stored = 0;
    size_t used = 0;
    while (*f) {
        char piece[160];
        int k = 0, suppress = 0, width = 0, ll = 0, h = 0, l = 0;
        while (*f && (*f != '%' || f[1] == '%') && k < 100) { /* text before the conversion */
            if (*f == '%') piece[k++] = *f++;
            piece[k++] = *f++;
        }
        char type = 0;
        if (*f == '%') {
            piece[k++] = *f++;
            if (*f == '*') { suppress = 1; piece[k++] = *f++; }
            while (*f >= '0' && *f <= '9') { width = width * 10 + *f - '0'; piece[k++] = *f++; }
            for (; *f && strchr("hlLqjzt", *f); f++) { if (*f == 'h') h++; else if (*f == 'l') l++; else ll = 1; }
            type = *f ? *f++ : 0;
            piece[k++] = type == 'i' ? 'd' : type;
            if (type == '[') { /* the set, up to the closing bracket (which may come first) */
                if (*f == '^') piece[k++] = *f++;
                if (*f == ']') piece[k++] = *f++;
                while (*f && *f != ']' && k < 150) piece[k++] = *f++;
                if (*f == ']') piece[k++] = *f++;
            }
        }
        piece[k] = 0;
        union { long long i; double d; float fl; char s[4096]; } tmp;
        int consumed = -1, n;
        char host[200];
        if (type == 'n') { if (!suppress) { wr32(rd32(args), (u32)used); args += 4; } continue; }
        /* host types: long long for 64 bit, otherwise int (stored narrower below); double for l with floats */
        int takes = type && !suppress;
        int is_float = type && strchr("eEfgGa", type);
        if (takes && ll && strchr("duxXo", type)) snprintf(host, sizeof host, "%.*sll%c%%n", k - 1, piece, piece[k - 1]);
        else if (takes && l && is_float) snprintf(host, sizeof host, "%.*sl%c%%n", k - 1, piece, piece[k - 1]);
        else snprintf(host, sizeof host, "%s%%n", piece);
        const char *fmt = host;
        if (takes) n = file ? fscanf(file, fmt, &tmp, &consumed) : sscanf(input + used, fmt, &tmp, &consumed);
        else n = file ? fscanf(file, fmt, &consumed) : sscanf(input + used, fmt, &consumed);
        if (takes && n == 1) {
            u32 p = rd32(args);
            args += 4;
            if (strchr("duxXoip", type) || type == 'i') {
                if (ll) wr64(p, tmp.i);
                else if (h == 1) wr16(p, (u16)(int)tmp.i);
                else if (h >= 2) wr8(p, (u8)(int)tmp.i);
                else wr32(p, (u32)(int)tmp.i);
            } else if (strchr("eEfgGa", type)) {
                if (l) wrf64(p, tmp.d); else wrf32(p, tmp.fl);
            } else if (type == 'c') {
                memcpy(host_ptr(p), tmp.s, width ? width : 1);
            } else { /* s and [ */
                memcpy(host_ptr(p), tmp.s, strlen(tmp.s) + 1);
            }
            stored++;
        }
        if (consumed < 0) return stored ? stored : (n == EOF ? EOF : 0);
        if (!file) used += consumed;
    }
    return stored;
}
IMP(sscanf) { RET(scan(c, 0, S(0), S(1), VARARGS(2))); }
IMP(fscanf) { RET(scan(c, stream(c, A(0)), 0, S(1), VARARGS(2))); }
