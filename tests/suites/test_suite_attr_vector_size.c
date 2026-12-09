// CCCC_FLAGS: --testing
#include <stddef.h>

// Suite: __attribute__((vector_size(n))) gives a type its size and alignment,
// and nothing else.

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
