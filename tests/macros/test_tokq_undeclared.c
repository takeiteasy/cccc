// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'nope'
// A splice error is reported where it is written.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    Token *t = ```
        a
        ${nope}
    ```;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
