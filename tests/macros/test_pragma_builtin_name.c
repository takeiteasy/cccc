// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '#pragma emit' is built in

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("emit"))]]
Token *f(TokCursor *args) { return NULL; }
int main(void) { return 42; }
