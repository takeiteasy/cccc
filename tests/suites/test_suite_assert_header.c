// CCCC_FLAGS: --testing

// Suite: <assert.h> and NDEBUG.

#include <cccc/testing.h>
#include <assert.h>
#pragma cccc suite begin "assert_header"

static int calls;
static int count(int result) {
    calls++;
    return result;
}

[[cccc::test]] void test_passing(void) {
    calls = 0;
    assert(count(1));
    assert(count(0) || count(2) == 2);
    AssertEq(calls, 3);
}
[[cccc::test(exit_code = 134)]] void test_failing(void) { assert(count(0)); }

#define NDEBUG
#include <assert.h>
[[cccc::test]] void test_switched_off(void) {
    calls = 0;
    assert(count(0));
    AssertEq(calls, 0);
}

#undef NDEBUG
#include <assert.h>
[[cccc::test(exit_code = 134)]] void test_switched_on_again(void) {
    assert(count(0));
}
[[cccc::test]] void test_is_an_expression(void) {
    int x = (assert(count(1)), 5);
    AssertEq(x, 5);
}

#pragma cccc suite end
