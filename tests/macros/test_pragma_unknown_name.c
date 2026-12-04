// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: namespace 't' has handlers

[[cccc::comptime(pragma("t", "line"))]]
Token *line(TokCursor *args) { return NULL; }
#pragma t other
int main(void) { return 42; }
