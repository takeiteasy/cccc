// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: no case of syntax macro 'run' matches: expected tokens before ';'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("run $x... ;"))]]
Token *run(Token *x) {
    return x;
}

int main(void) {
    run;
    return 0;
}
