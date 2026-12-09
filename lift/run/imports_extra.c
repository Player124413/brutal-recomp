/* Imports the game rarely or never reaches: libstdc++ std::string (copy on write, i386 layout), C++ runtime
   and exception entry points, rumble, passwd, popen and others. Everything here is either exact or fails
   in the way the real system would without the feature (no rumble, no shell, no stack traces). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
#include "runtime.h"

/* ---- std::string: the object is one pointer to the characters; before them lie length, capacity and
   reference count (12 bytes). The empty string points behind _S_empty_rep_storage (a copy relocation at
   0x09916c44 in this binary, all zero). */
enum { REP = 12, EMPTY_REP = 0x09916c44 };
static u32 new_string(const char *s, u32 n) {
    u32 rep = heap_alloc(REP + n + 1, 16);
    wr32(rep, n); wr32(rep + 4, n); wr32(rep + 8, 0);
    memcpy(host_ptr(rep + REP), s, n);
    ((char *)host_ptr(rep + REP))[n] = 0;
    return rep + REP;
}
/* std::string::string(const char *, const allocator &) */
IMP(_ZNSsC1EPKcRKSaIcE) {
    if (!A(1)) die(c, "basic_string::_S_construct null not valid");
    wr32(A(0), new_string(S(1), strlen(S(1))));
}
/* std::string::string(const string &, size_type pos, size_type n) */
IMP(_ZNSsC1ERKSsjj) {
    u32 data = rd32(A(1)), len = rd32(data - REP), pos = A(2), n = A(3);
    if (pos > len) die(c, "basic_string::basic_string: pos (%u) > size (%u)", pos, len);
    if (n > len - pos) n = len - pos;
    wr32(A(0), new_string((char *)host_ptr(data + pos), n));
}
/* std::string::~string() */
IMP(_ZNSsD1Ev) {
    u32 rep = rd32(A(0)) - REP;
    if (rep == EMPTY_REP) return;
    int refs = (int)rd32(rep + 8);
    if (refs <= 0) heap_free(rep); else wr32(rep + 8, refs - 1);
}
/* std::string::_Rep::_M_destroy(const allocator &) */
IMP(_ZNSs4_Rep10_M_destroyERKSaIcE) { heap_free(A(0)); }
/* std::string::compare(const char *) const */
IMP(_ZNKSs7compareEPKc) {
    u32 data = rd32(A(0)), size = rd32(data - REP), len = strlen(S(1)), n = size < len ? size : len;
    int r = memcmp(host_ptr(data), S(1), n);
    if (!r) { long d = (long)size - (long)len; r = d > 0x7fffffff ? 0x7fffffff : d < -0x7fffffff - 1 ? -0x7fffffff - 1 : (int)d; }
    RET(r);
}
IMP(_ZSt20__throw_length_errorPKc) { die(c, "std::length_error: %s", S(0)); }
IMP(_ZSt17__throw_bad_allocv) { die(c, "std::bad_alloc"); }

/* ---- C++ runtime: reached only by exceptions (the game throws none), pure virtual calls and terminate */
IMP(__cxa_pure_virtual) { die(c, "pure virtual function called"); }
IMP(__cxa_call_unexpected) { die(c, "unexpected exception"); }
IMP(_Unwind_Resume) { die(c, "_Unwind_Resume: exception unwinding is not supported"); }
IMP(__gxx_personality_v0) { die(c, "__gxx_personality_v0: exception unwinding is not supported"); }
IMP(_ZSt9terminatev) { die(c, "std::terminate"); }
IMP(__libc_start_main) { die(c, "__libc_start_main: the program is started by the loader"); }

/* ---- libc */
IMP(__isoc99_fscanf) { void (*f)(Cpu *) = find_import("fscanf"); f(c); }
IMP(raise) { RET(raise(A(0))); }
IMP(perror) { perror(P(0) ? S(0) : 0); }
IMP(popen) { set_guest_errno(38 /* ENOSYS */); RET(0); }
IMP(pclose) { set_guest_errno(10 /* ECHILD */); RET(-1); }
IMP(dlerror) { RET(0); }
IMP(backtrace) { RET(0); }
IMP(backtrace_symbols) { RET(0); }
IMP(utimes) { /* struct timeval of the guest: two 32 bit fields */
    struct timeval tv[2];
    if (P(1)) for (int i = 0; i < 2; i++) { tv[i].tv_sec = (s32)rd32(A(1) + 8 * i); tv[i].tv_usec = (s32)rd32(A(1) + 8 * i + 4); }
    int r = utimes(S(0), P(1) ? tv : 0);
    if (r) set_guest_errno(errno == ENOENT ? 2 : errno == EACCES ? 13 : errno == EPERM ? 1 : 5);
    RET(r);
}
IMP(getpwuid) { /* struct passwd: name, passwd, uid, gid, gecos, dir, shell */
    static u32 pw;
    if (!pw) {
        pw = heap_alloc(28, 16);
        u32 name = heap_alloc(16, 16), dir = heap_alloc(16, 16);
        strcpy(host_ptr(name), "user"); strcpy(host_ptr(dir), "/");
        wr32(pw, name); wr32(pw + 4, name); wr32(pw + 8, 1000); wr32(pw + 12, 1000);
        wr32(pw + 16, name); wr32(pw + 20, dir); wr32(pw + 24, dir);
    }
    RET(pw);
}

/* ---- rumble: the pad has no haptic device for the game (SDL_JoystickIsHaptic says no) */
IMP(SDL_HapticRumbleSupported) { RET(0); }
IMP(SDL_HapticOpenFromJoystick) { RET(0); }
IMP(SDL_HapticRumbleInit) { RET(-1); }
IMP(SDL_HapticRumblePlay) { RET(-1); }
IMP(SDL_HapticRumbleStop) { RET(-1); }
IMP(SDL_HapticClose) { }
