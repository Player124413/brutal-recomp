/* setjmp/longjmp: guest callee saved registers plus a host jmp_buf, keyed by
   the address of the guest jmp_buf. Per thread. */
#include "guest_jmp.h"
#include "runtime.h"

typedef struct { u32 key, bx, si, di, bp, sp, top; jmp_buf host; } Slot;
enum { SLOTS = 256 };
static __thread Slot slots[SLOTS], *current;

static Slot *slot(Cpu *c, u32 key, int create) {
    for (int i = 0; i < SLOTS; i++)
        if (slots[i].key == key) return &slots[i];
    for (int i = 0; create && i < SLOTS; i++)
        if (!slots[i].key) { slots[i].key = key; return &slots[i]; }
    /* Full: a buffer below the stack pointer sat in a frame that has returned. */
    for (int i = 0; create && i < SLOTS; i++)
        if (slots[i].key < c->sp.e && c->sp.e - slots[i].key < 0x1000000) { slots[i].key = key; return &slots[i]; }
    die(c, "no jmp_buf slot for %08x", key);
}
jmp_buf *guest_setjmp_env(Cpu *c) {
    current = slot(c, A(0), 1);
    current->bx = c->bx.e; current->si = c->si.e; current->di = c->di.e;
    current->bp = c->bp.e; current->sp = c->sp.e + 4; current->top = c->top;
    return &current->host;
}
void guest_setjmp_done(Cpu *c, int value) {
    if (value) {
        c->bx.e = current->bx; c->si.e = current->si; c->di.e = current->di;
        c->bp.e = current->bp; c->sp.e = current->sp; c->top = current->top;
    } else c->sp.e += 4;
    c->a.e = value;
}
IMP(_longjmp) {
    current = slot(c, A(0), 0);
    _longjmp(current->host, A(1) ? A(1) : 1);
}
