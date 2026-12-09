// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: vector_size has no lowered C spelling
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

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_add(void) {
    xmm a, b;
    xmm c = a + b;
}

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_compare(void) {
    xmm a, b;
    int c = a == b;
}

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_cast(void) {
    xmm a;
    int c = (int)a;
}

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_argument(void) {
    void sink(float *);
    xmm a;
    sink(a);
}

[[cccc::test(expect_compile_error = true, error = "not an lvalue")]]
void test_no_assign(void) {
    xmm a, b;
    a = b;
}

[[cccc::test(expect_compile_error = true,
             error = "a vector cannot be passed by value")]]
void test_no_parameter(void) {
    void take(xmm x);
}

[[cccc::test(expect_compile_error = true,
             error = "a function cannot return a vector")]]
void test_no_return(void) {
    xmm give(void);
}

[[cccc::test(expect_compile_error = true,
             error = "multiple of the element size")]]
void test_bad_size(void) {
    typedef float odd __attribute__((vector_size(6)));
}
