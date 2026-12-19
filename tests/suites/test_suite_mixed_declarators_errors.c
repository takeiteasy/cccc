// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Consolidated suite: constraints on function declarators.

#include <cccc/testing.h>
#pragma cccc suite begin "mixed_declarators_errors"

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_block_static_function(void) {
    static int g(void);
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_block_static_after_object(void) {
    static int v, g(void);
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_block_static_before_object(void) {
    static int g(void), v;
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_for_static_function(void) {
    for (static int g(void);;)
        break;
}

[[cccc::test(error = "constexpr is only supported for object definitions")]]
void test_constexpr_function_in_list(void) {
    constexpr int v = 0, g(void);
}

#pragma cccc suite end
