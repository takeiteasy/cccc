// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: end' without a begin

[[cccc::comptime(pragma("t", "block"))]]
Token *block(TokCursor *args, Token *body) { return NULL; }
#pragma t block end
int main(void) { return 42; }
