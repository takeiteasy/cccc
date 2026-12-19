// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': '\$x:expr' needs a literal after it

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $x:expr $y ;"))]]
Token *m(Token *x, Token *y) {
    return x;
}

int main(void) {
    return 0;
}
