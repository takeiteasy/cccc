// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -fno-comptime
// CCCC_EXPECT_STDERR: 't line' is a pragma handler and -fno-comptime is set

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "line"))]]
Token *line(TokCursor *args) { return NULL; }
#pragma t line
int main(void) { return 42; }
