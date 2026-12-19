// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a Token \* is not a Node \*; build one with Quote\(\)
// Node templates come from Quote().

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    return `42`;
}

int main(void) {
    return f();
}
