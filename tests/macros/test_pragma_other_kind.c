// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: both a pragma handler and another kind

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "x"), syntax("x"))]]
Token *f(TokCursor *args) { return NULL; }
int main(void) { return 42; }
