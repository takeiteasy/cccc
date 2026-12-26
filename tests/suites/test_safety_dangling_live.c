// CCCC_FLAGS: --testing --safety=dangling
// CCCC_NATIVE_SKIP: --safety is VM-only
// Live memory where an ended function had a local whose address escaped is not
// reported. Each test calls dirty() first, so such tags cover the stack below.
#include <cccc/testing.h>
#include <complex.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <string.h>

static void fill(long *p, int n) {
    for (int i = 0; i < n; i++)
        p[i] = i;
}

static void dirty(void) {
    long all[64];
    fill(all, 64);
}

typedef struct {
    long a, b, c;
} S;

static long by_value(S s) {
    S *p = &s;
    return p->a + p->c;
}

static S make(long v) { return (S){v, v + 1, v + 2}; }

static long sum(int n, ...) {
    va_list ap;
    long    total = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++)
        total += va_arg(ap, long);
    va_end(ap);
    return total;
}

static void clean(int *p) { *p += 1; }

[[cccc::test]]
void structs(void) {
    dirty();
    AssertEq(by_value((S){40, 0, 2}), 42);
    dirty();
    AssertEq(make(40).c, 42);
    S s = {1, 2, 3}, *p = &s;
    AssertEq(p->b, 2);
}

[[cccc::test]]
void arrays_as_values(void) {
    dirty();
    int a[4] = {1, 2, 3, 4}, on = 1, total = 0;
    int *p = on ? a : a + 1;
    for (int i = 0; i < 4; i++)
        total += p[i];
    AssertEq(total, 10);
}

[[cccc::test]]
void compound_literals(void) {
    dirty();
    int *p = (int[]){40, 2};
    AssertEq(p[0] + p[1], 42);
}

[[cccc::test]]
void variadic_arguments(void) {
    dirty();
    AssertEq(sum(3, 1L, 2L, 3L), 6);
    dirty();
    AssertEq(sum(12, 1L, 2L, 3L, 4L, 5L, 6L, 7L, 8L, 9L, 10L, 11L, 12L), 78);
}

[[cccc::test]]
void blocks_and_nested_functions(void) {
    dirty();
    int k = 40, m = 2;
    AssertEq(^{ return k + m; }(), 42);
    int inner(void) { return k + m; }
    AssertEq(inner(), 42);
}

[[cccc::test]]
void wide_integers(void) {
    dirty();
    _BitInt(128) w = ((_BitInt(128))1 << 90) + 7;
    AssertEq((int)(w >> 90) + (int)(w & 7), 8);
}

[[cccc::test]]
void complex_and_atomics(void) {
    dirty();
    _Complex double z = 1.0 + 2.0 * I, *q = &z;
    AssertEq((int)cimag(*q), 2);
    _Atomic S s;
    atomic_store(&s, ((S){1, 2, 3}));
    S old = atomic_exchange(&s, ((S){4, 5, 6}));
    AssertEq(old.c, 3);
}

[[cccc::test]]
void cleanup_handlers(void) {
    dirty();
    for (int i = 0; i < 2; i++) {
        [[gnu::cleanup(clean)]] int x = i;
        AssertEq(x, i);
    }
}
