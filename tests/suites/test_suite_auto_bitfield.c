// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: a bit-field gives an inferred declaration no type.

#include <cccc/testing.h>

static struct {
    int b : 5;
} s = {3};

#pragma cccc suite begin "auto_bitfield"

[[cccc::test(error = "cannot apply '__auto_type' to a bitfield")]]
void test_gnu(void) {
    __auto_type q = s.b;
}
[[cccc::test(error = "cannot apply 'auto' to a bitfield")]]
void test_c23(void) {
    auto q = s.b;
}
[[cccc::test(error = "cannot apply 'auto' to a bitfield")]]
void test_parenthesized(void) {
    static auto q = (s.b);
}
[[cccc::test]] void test_value(void) {
    auto q = s.b + 0;
    AssertEq(q, 3);
}

#pragma cccc suite end
