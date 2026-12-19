// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: _Alignas on a variable cannot lower its alignment, though aligned can.

#include <cccc/testing.h>
[[cccc::test(expect_compile_error = true,
             error = "requested alignment is less than minimum alignment")]]
void test_alignas_cannot_lower(void) {
    _Alignas(2) long long x;
}

[[cccc::test(expect_compile_error = true,
             error = "requested alignment is less than minimum alignment")]]
void test_alignas_cannot_lower_beside_aligned(void) {
    _Alignas(2) long long x __attribute__((aligned(1)));
}
