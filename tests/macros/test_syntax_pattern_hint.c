// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected ';' \('\$x' is one token or group; use \$x:expr or \$x\.\.\. for more\)

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("one $x ;"))]]
Token *one(Token *x) {
    return `${x};`;
}

int main(void) {
    one 1 + 2;
    return 0;
}
