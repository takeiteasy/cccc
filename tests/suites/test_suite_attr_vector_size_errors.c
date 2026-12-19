// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: what a vector_size type refuses.

#include <cccc/testing.h>
typedef float xmm __attribute__((vector_size(16)));
typedef float ymm __attribute__((vector_size(32)));
typedef int   xi __attribute__((vector_size(16)));

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_pointer_conversion(void) {
    xmm    a;
    float *p = a;
}

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_dereference(void) {
    xmm   a;
    float f = *a;
}

[[cccc::test(expect_compile_error = true,
             error = "vector values are not supported")]]
void test_no_reversed_subscript(void) {
    xmm   a;
    float f = 2[a];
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

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when assigning")]]
void test_no_assign_other_vector(void) {
    xi a;
    xmm b;
    b = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when assigning")]]
void test_no_assign_scalar(void) {
    xmm a;
    a = 1.0f;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing")]]
void test_no_init_from_other_vector(void) {
    xi a;
    xmm b = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing")]]
void test_no_init_from_other_width(void) {
    ymm a;
    xmm b = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing")]]
void test_no_init_from_scalar(void) {
    xmm b = 1.0f;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing")]]
void test_no_braced_vector_element(void) {
    xmm a = {1};
    xmm b = {a};
}

[[cccc::test(expect_compile_error = true,
             error = "not a compile-time constant")]]
void test_no_global_init_from_variable(void) {
    static xmm g = {1, 2, 3, 4};
    static xmm h = g;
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
