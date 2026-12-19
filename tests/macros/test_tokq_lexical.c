// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unclosed char literal
// A template that does not tokenize.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    Token *t = ```
        a 'b
    ```;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
