/* Guest setjmp: the host setjmp has to sit in the frame of the lifted caller,
   so the translator expands the call to this macro instead of an import. */
#ifndef GUEST_JMP_H
#define GUEST_JMP_H
#include <setjmp.h>
#include "cpu.h"
#ifdef __SWITCH__ /* newlib has no signal mask to leave out */
#define _setjmp(env) setjmp(env)
#define _longjmp(env, value) longjmp(env, value)
#endif
jmp_buf *guest_setjmp_env(Cpu *c);        /* host buffer for the guest jmp_buf */
void guest_setjmp_done(Cpu *c, int value); /* pops the return address */
#define GUEST_SETJMP(c) \
    do { jmp_buf *env_ = guest_setjmp_env(c); int value_ = _setjmp(*env_); guest_setjmp_done(c, value_); } while (0)
#endif
