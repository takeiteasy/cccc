// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax\(\.\.\.\) needs a function definition
// Only a definition registers.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("f"))]]
Token *f(TokCursor *c);

int main(void) {
    return 0;
}
