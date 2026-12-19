// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm': unknown capture kind 'word'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $x:word ;"))]]
Token *m(Token *x) {
    return x;
}

int main(void) {
    return 0;
}
