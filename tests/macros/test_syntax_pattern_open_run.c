// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': '\$x\.\.\.' needs a literal after it

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $x..."))]]
Token *m(Token *x) {
    return x;
}

int main(void) {
    return 0;
}
