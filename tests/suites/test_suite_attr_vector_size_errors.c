// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: what a vector_size type refuses.

typedef float xmm __attribute__((vector_size(16)));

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
