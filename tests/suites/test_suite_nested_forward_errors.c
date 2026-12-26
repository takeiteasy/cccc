// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Suite: `auto` declarations of nested functions without a matching definition.

#include <cccc/testing.h>

[[cccc::test(error = "nested function 'missing' declared but never defined")]]
void test_forward_never_defined(void) {
    auto int missing(int);
}

[[cccc::test(error = "nested function 'inner' declared but never defined")]]
void test_forward_defined_in_an_inner_block(void) {
    auto int inner(int);
    {
        int inner(int x) {
            return x;
        }
        (void)inner(1);
    }
}

[[cccc::test(error = "conflicting types for 'conflict'")]]
void test_forward_conflicting_type(void) {
    auto int conflict(int);
    long conflict(int x) {
        return x;
    }
}

[[cccc::test(error = "follows a declaration that is not nested")]]
void test_forward_after_plain_declaration(void) {
    int      plain(int);
    auto int plain(int);
}
