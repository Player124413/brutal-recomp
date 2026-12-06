/* x86 allows locked 8 byte operations on any address, ARM64 only aligned ones.
   Misaligned ones share a lock; they are atomic against each other, not against
   plain or narrower atomic accesses. */
#ifndef GUEST_ATOMIC_H
#define GUEST_ATOMIC_H
#include "cpu.h"
__attribute__((weak)) char guest_split_lock;
static inline int guest_cas64(u32 a, u64 *want, u64 value) {
    if (!(a & 7))
        return __atomic_compare_exchange_n((u64 *)GPTR(a), want, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    while (__atomic_test_and_set(&guest_split_lock, __ATOMIC_ACQUIRE)) {}
    u64 now = rd64(a);
    int equal = now == *want;
    if (equal) wr64(a, value); else *want = now;
    __atomic_clear(&guest_split_lock, __ATOMIC_RELEASE);
    return equal;
}
#endif
