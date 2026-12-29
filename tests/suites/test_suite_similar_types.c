// Structs of one shape are told apart wherever a native build respells a type.
#include <stdatomic.h>
#include <cccc/testing.h>

struct Small { short x; char y; char z; };
struct Large { int x; char y; int z; };
struct Floats { float x; char y; double z; };

static const struct Small small[2]   = {{1, 2, 3}, {4, 5, 6}};
static const struct Large large[2]   = {{1, 2, 3}, {40000, 5, 6}};
static const struct Floats floats[2] = {{1, 2, 3}, {1.5f, 5, 2.5}};

@test void const_arrays(void) {
    volatile int i = 1;
    AssertEq(small[i].x, 4);
    AssertEq(large[i].x, 40000);
    AssertEq(large[i].z, 6);
    AssertTrue(floats[i].x == 1.5f);
    AssertTrue(floats[i].z == 2.5);
}

@test void const_rows(void) {
    static const struct Small s[2][2] = {{{1}, {2}}, {{3}, {4, 5, 6}}};
    static const struct Large l[2][2] = {{{1}, {2}}, {{3}, {70000, 5, 6}}};
    volatile int i = 1;
    AssertEq(s[i][i].z, 6);
    AssertEq(l[i][i].x, 70000);
    AssertEq(l[i][i].z, 6);
}

@test void atomic_elements(void) {
    static _Atomic short     s[2] = {1, 2};
    static _Atomic int       w[2] = {3, 70000};
    static _Atomic long long q[2] = {5, 1ll << 40};
    volatile int i = 1;
    AssertEq(atomic_load(&s[i]), 2);
    AssertEq(atomic_load(&w[i]), 70000);
    AssertTrue(atomic_load(&q[i]) == 1ll << 40);
    AssertEq(atomic_fetch_add(&w[i], 1), 70000);
    AssertEq(w[i], 70001);
}

@test void atomic_casts(void) {
    volatile int i = 70000;
    AssertTrue((_Atomic(long long))i << 20 == 70000ll << 20);
    AssertTrue((_Atomic(short))i == 4464);
    AssertTrue((_Atomic(int))i == 70000);
}

struct __attribute__((packed)) Packed {
    char             c;
    _Atomic(short)   s;
    _Atomic(int)     w;
};

@test void packed_atomics(void) {
    static struct Packed p = {1, 2, 70000};
    AssertEq(p.s, 2);
    AssertEq(p.w, 70000);
    p.w = 80000;
    p.s = 3;
    AssertEq(p.s, 3);
    AssertEq(p.w, 80000);
}
