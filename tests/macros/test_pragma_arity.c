// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a pragma handler must be declared

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "x"))]]
Token *f(void) { return NULL; }
int main(void) { return 42; }
