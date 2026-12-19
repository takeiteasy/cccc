// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs the directive form

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "block"))]]
Token *block(TokCursor *args, Token *body) { return NULL; }
_Pragma("t block begin")
int main(void) { return 42; }
