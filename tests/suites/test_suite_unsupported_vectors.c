// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// SIMD vector attributes other than vector_size are rejected, not silently
// ignored.

#include <cccc/testing.h>
#pragma cccc suite begin "unsupported_vectors"

[[cccc::test(error = "'ext_vector_type' is not supported")]]
void test_ext_vector_type_is_rejected(void) {
    typedef float f4 __attribute__((ext_vector_type(4)));
    f4            v;
    (void)v;
}

[[cccc::test(error = "'neon_vector_type' is not supported")]]
void test_neon_vector_type_is_rejected(void) {
    typedef float f4 __attribute__((neon_vector_type(4)));
    f4            v;
    (void)v;
}

[[cccc::test(error = "'neon_polyvector_type' is not supported")]]
void test_neon_polyvector_type_is_rejected(void) {
    typedef unsigned char p8 __attribute__((neon_polyvector_type(8)));
    p8                    v;
    (void)v;
}

#pragma cccc suite end
