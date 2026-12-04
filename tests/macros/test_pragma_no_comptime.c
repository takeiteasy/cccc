// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --no-comptime
// CCCC_EXPECT_STDERR: 't line' is a pragma handler and --no-comptime is set

[[cccc::comptime(pragma("t", "line"))]]
Token *line(TokCursor *args) { return NULL; }
#pragma t line
int main(void) { return 42; }
