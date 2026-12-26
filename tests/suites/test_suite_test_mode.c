// CCCC_FLAGS: --testing
// Consolidated suite: --testing mode macros.

#include <cccc/testing.h>

// [from test_mode_macro_test.c]
// __CCCC_TEST_MODE__ is defined in testing mode; others are not.
#pragma cccc suite begin "test_mode/macros"

[[cccc::test]]
void test_mode_macro(void) {
#ifndef __CCCC_TEST_MODE__
    AssertTrue(0);
#endif
#ifdef __CCCC_COMP_MODE__
    AssertTrue(0);
#endif
#ifdef __CCCC_BUILD_MODE__
    AssertTrue(0);
#endif
    AssertTrue(1);
}

#pragma cccc suite end
