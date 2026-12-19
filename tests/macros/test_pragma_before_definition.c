// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: comes before a handler of namespace

#pragma cccc comptime include <cccc/reflection.h>
#pragma t line
[[cccc::comptime(pragma("t", "line"))]]
Token *line(TokCursor *args) { return NULL; }
int main(void) { return 42; }
