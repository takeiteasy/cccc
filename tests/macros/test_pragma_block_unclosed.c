// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: needs a matching end

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "block"))]]
Token *block(TokCursor *args, Token *body) { return NULL; }
#pragma t block begin
int main(void) { return 42; }
