// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unclosed '.{2}' in token quote
// A splice with no closing brace.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    Token *t = `a ${b`;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
