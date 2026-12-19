// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: this value is not a Token \*
// A pointer that is not a token list.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    Token *t = `${"x"}`;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
