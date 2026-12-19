// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: no case of syntax macro 'one' matches: expected '\)'
// CCCC_EXPECT_STDERR: test_syntax_pattern_expr.c:13: .*int x = one
// `:expr` stops at a ',' that is not its literal.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("one ($x:expr)"))]]
Token *one(Token *x) {
    return x;
}

int main(void) {
    int x = one (1, 2);
    return x;
}
