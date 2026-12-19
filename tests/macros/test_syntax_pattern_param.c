// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': parameter 'y' names no capture

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $x ;"))]]
Token *m(Token *x, Token *y) {
    return x;
}

int main(void) {
    m 1;
    return 0;
}
