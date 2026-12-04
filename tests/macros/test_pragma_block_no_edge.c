// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected 'begin' or 'end'

[[cccc::comptime(pragma("t", "block"))]]
Token *block(TokCursor *args, Token *body) { return NULL; }
#pragma t block
int main(void) { return 42; }
