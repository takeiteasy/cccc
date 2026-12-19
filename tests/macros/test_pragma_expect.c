// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected an identifier

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "x"))]]
Token *f(TokCursor *args) { TokExpectIdent(args); return NULL; }
#pragma t x 1
int main(void) { return 42; }
