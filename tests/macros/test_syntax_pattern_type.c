// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': parameter 'x' must be a 'Token \*'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $x ;"))]]
Token *m(int x) {
    return NULL;
}

int main(void) {
    m 1;
    return 0;
}
