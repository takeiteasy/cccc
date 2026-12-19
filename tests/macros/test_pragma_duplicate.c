// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: has two handlers

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "line"))]]
Token *line(TokCursor *args) { return NULL; }
[[cccc::comptime(pragma("t", "line"))]]
Token *again(TokCursor *args) { return NULL; }
int main(void) { return 42; }
