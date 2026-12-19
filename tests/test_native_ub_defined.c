// CCCC_FLAGS: -- -O2
// What C leaves undefined behaves as in the VM, in native output at -O2.
#include <limits.h>

static volatile int       vi;
static volatile long long vl;
static volatile unsigned  vu;

[[gnu::noinline]] static int wraps(int a) { return a + 1 > a; }
[[gnu::noinline]] static int mul_div(int a) { return a * a / a; }
[[gnu::noinline]] static int shl(int x, int n) { return x << n; }
[[gnu::noinline]] static int shr(int x, int n) { return x >> n; }
[[gnu::noinline]] static unsigned ushl(unsigned x, int n) { return x << n; }
[[gnu::noinline]] static long long lshl(long long x, int n) { return x << n; }
[[gnu::noinline]] static int pun(int *i, float *f) {
    *i = 1;
    *f = 2.0f;
    return *i;
}

int main(void) {
    if (wraps(INT_MAX) != 0)
        return 1;
    vi = 65536;
    if (mul_div(vi) != 0)
        return 2;
    if (shl(1, 33) != 0 || shl(1, -1) != 0 || shr(8, 33) != 0)
        return 3;
    if (shr(-8, 40) != -1 || ushl(1, 32) != 0 || lshl(1, 64) != 1)
        return 4;
    int c = 1 << 33;
    if (c != 0)
        return 5;
    float f;
    if (pun((int *)&f, &f) != 1073741824)
        return 6;
    vi = INT_MIN;
    int m1 = -1;
    if (vi / m1 != INT_MIN || vi % m1 != 0)
        return 7;
    vl = LLONG_MIN;
    long long l1 = -1;
    if (vl / l1 != LLONG_MIN || vl % l1 != 0)
        return 8;
    vu = UINT_MAX;
    unsigned u1 = UINT_MAX;
    if (vu / u1 != 1 || vu % u1 != 0)
        return 9;
    return 42;
}
