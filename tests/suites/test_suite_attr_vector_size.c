// CCCC_FLAGS: --testing
#include <cccc/testing.h>
#include <stddef.h>

// Suite: __attribute__((vector_size(n))) gives a type its size, alignment and
// elements, and a vector is copied whole.

typedef float  xmm __attribute__((vector_size(16)));
typedef float  ymm __attribute__((vector_size(32), aligned(16)));
typedef double zmm __attribute__((vector_size(64), aligned(16)));
typedef int    v8 __attribute__((vector_size(32)));
typedef char   v4c __attribute__((vector_size(4)));
typedef int    c23_v [[gnu::vector_size(16)]];

// glibc's <bits/link.h> on x86_64.
typedef struct {
    xmm xmm_[8];
    ymm ymm_[2];
    zmm zmm_[1];
    long tail;
} Regs;

[[cccc::test]] void test_sizes(void) {
    AssertEq(sizeof(xmm), 16);
    AssertEq(sizeof(ymm), 32);
    AssertEq(sizeof(zmm), 64);
    AssertEq(sizeof(v4c), 4);
    AssertEq(sizeof(Regs), 8 * 16 + 2 * 32 + 64 + 16);
}

[[cccc::test]] void test_alignment(void) {
    AssertEq(_Alignof(xmm), 16);
    AssertEq(_Alignof(ymm), 16);
    AssertEq(_Alignof(zmm), 16);
    AssertEq(_Alignof(Regs), 16);
    AssertEq(offsetof(Regs, ymm_), 128);
    AssertEq(offsetof(Regs, tail), 256);
#ifdef __aarch64__
    AssertEq(_Alignof(v8), 16);
#else
    AssertEq(_Alignof(v8), 32);
#endif
}

[[cccc::test]] void test_c23_spelling_and_void_cast(void) {
    c23_v v = {1, 2, 3, 4};
    (void)v;
    AssertEq(sizeof(v), 16);
}

[[cccc::test]] void test_elements(void) {
    xmm a = {1, 2, 3, 4};
    a[2] = 7;
    AssertEq((int)a[0] + (int)a[2], 8);
    AssertEq(sizeof(a) / sizeof(a[0]), 4);
}

static xmm g_vec = {1, 2, 3, 4};
static xmm g_arr[2] = {{1, 2, 3, 4}, {5, 6, 7, 8}};

[[cccc::test]] void test_element_updates(void) {
    xmm a = {1, 2, 3, 4};
    a[1]++;
    a[0] += 2;
    AssertEq((int)a[0] + (int)a[1], 6);
}

[[cccc::test]] void test_pointers_and_arrays_of_vectors(void) {
    xmm  a[2] = {{1, 2, 3, 4}, {5, 6, 7, 8}};
    xmm *p    = &a[1];
    AssertEq((int)(*p)[2], 7);
    AssertEq((int)a[0][3], 4);
    p[-1][0] = 9;
    AssertEq((int)a[0][0], 9);
    AssertEq((long)((char *)p - (char *)a), 16);
}

[[cccc::test]] void test_element_address(void) {
    xmm    a = {1, 2, 3, 4};
    float *q = &a[1];
    *q       = 8;
    AssertEq((int)a[1], 8);
    AssertEq((int)(0 ? a : a)[3], 4);
}

[[cccc::test]] void test_static_vectors(void) {
    AssertEq((int)g_vec[3], 4);
    AssertEq((int)g_arr[1][0], 5);
    g_vec[0] = 5;
    AssertEq((int)g_vec[0], 5);
}

[[cccc::test]] void test_cast_to_vector_pointer(void) {
    float f[4] = {1, 2, 3, 4};
    xmm  *p    = (xmm *)f;
    AssertEq((int)(*p)[2], 3);
}

xmm g_copy = {1, 2, 3, 4};
xmm g_lit  = (xmm){5, 6, 7, 8};

[[cccc::test]] void test_copy_initialisation(void) {
    xmm a = {1, 2, 3, 4};
    xmm b = a;
    a[0]  = 9;
    AssertEq(b[0], 1);
    AssertEq(b[3], 4);
    AssertEq(a[0], 9);
    xmm c = g_copy;
    AssertEq(c[2], 3);
    const xmm d = a;
    AssertEq(d[0], 9);
}

[[cccc::test]] void test_assignment(void) {
    xmm a = {1, 2, 3, 4}, b;
    b     = a;
    a[1]  = 7;
    AssertEq(b[1], 2);
    AssertEq(b[3], 4);
    g_copy = a;
    AssertEq(g_copy[1], 7);
    xmm *p = &a;
    xmm  c;
    c = *p;
    AssertEq(c[1], 7);
}

[[cccc::test]] void test_compound_literals(void) {
    xmm a = (xmm){9, 9, 9, 9};
    AssertEq(a[2], 9);
    AssertEq(g_lit[3], 8);
}

[[cccc::test]] void test_copies_inside_aggregates(void) {
    xmm a = {1, 2, 3, 4};
    xmm b = {5, 6, 7, 8};
    xmm arr[2] = {a, b};
    AssertEq(arr[0][3], 4);
    AssertEq(arr[1][0], 5);
    struct { xmm v; int k; } s = {a, 42};
    AssertEq(s.v[2], 3);
    AssertEq(s.k, 42);
    struct { xmm v; xmm w; } t = {.w = a, .v = b};
    AssertEq(t.v[0], 5);
    AssertEq(t.w[0], 1);
}

[[cccc::test]] void test_elided_braces(void) {
    static struct { v8 v; int k; } g = {1, 2, 3, 4, 5, 6, 7, 8, 42};
    AssertEq(g.v[7], 8);
    AssertEq(g.k, 42);
    struct { c23_v v[2]; int k; } z = {0};
    AssertEq(z.v[1][3], 0);
    c23_v whole = {9, 8, 7, 6};
    c23_v a[3]  = {1, 2, 3, 4, whole, 7};
    AssertEq(a[0][3], 4);
    AssertEq(a[1][0], 9);
    AssertEq(a[2][0], 7);
    struct { c23_v v; int k; } o = {.v = whole, .v[1] = 5, .k = 2};
    AssertEq(o.v[0], 9);
    AssertEq(o.v[1], 5);
}

[[cccc::test]] void test_element_of_a_value(void) {
    c23_v a = {1, 2, 3, 4}, b = {5, 6, 7, 8};
    int   n = 1;
    AssertEq((n ? a : b)[1], 2);
    AssertEq((a = b)[2], 7);
    AssertEq(({ b; })[3], 8);
    AssertEq(_Generic(a, c23_v: 1, int *: 2, default: 3), 1);
}

// Never called, so the VM does not compile it.
static inline void unused_add(c23_v *a) {
    *a += 1;
}
