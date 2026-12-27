// _Atomic members that a packed struct misaligns, across a 16-byte boundary.
// CCCC_NATIVE_GCC_MACOS_SKIP: gcc's own code for such an object faults
#include <stdatomic.h>

struct four {
    short a, b, c, d;
};

struct __attribute__((packed)) P {
    char                 c[14];
    _Atomic int          a[4];
    char                 d[12];
    _Atomic float        f;
    char                 e[8];
    _Atomic long         l;
    char                 g[4];
    _Atomic(struct four) s;
    int                  plain[3];
    _Atomic int         *loaded;
} p __attribute__((aligned(16)));

static _Atomic int aligned_ints[2];

static int through_pointer(struct P *x, int i) {
    x->a[i] = 3;
    x->a[i] += 2;
    x->a[i] *= 3;
    return x->a[i];
}

int main(void) {
    if (through_pointer(&p, 0) != 15 || p.a[1] != 0)
        return 1;
    if (atomic_exchange(&p.a[0], 5) != 15 || p.a[0]++ != 5)
        return 2;
    int expected = 6;
    if (!atomic_compare_exchange_strong(&p.a[0], &expected, 7) ||
        atomic_compare_exchange_strong(&p.a[0], &expected, 8) || expected != 7)
        return 3;
    p.f = 1.5f;
    p.f += 1;
    atomic_fetch_add(&p.f, 1);
    if (p.f != 3.5f)
        return 4;
    p.l = 40;
    p.l /= 4;
    if (atomic_fetch_add(&p.l, 1) != 10 || atomic_load(&p.l) != 11)
        return 5;
    p.s           = (struct four){1, 2, 3, 4};
    struct four s = p.s;
    if (s.a != 1 || s.d != 4)
        return 6;
    for (int i = 0; i < 3; i++)
        if (__atomic_fetch_add(&p.plain[i], 4, __ATOMIC_SEQ_CST) != 0 ||
            __atomic_fetch_sub(&p.plain[i], 1, __ATOMIC_SEQ_CST) != 4 ||
            __atomic_exchange_n(&p.plain[i], 9, __ATOMIC_SEQ_CST) != 3 ||
            __atomic_load_n(&p.plain[i], __ATOMIC_SEQ_CST) != 9)
            return 8;
    p.loaded = aligned_ints;
    p.loaded[1] = 4;
    p.loaded[1] += 1;
    if (aligned_ints[1] != 5)
        return 7;
    return 42;
}
