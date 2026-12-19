// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pragma handler 't x' must be declared

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("t", "x"))]]
Token *f(int n) { return NULL; }
#pragma t x
int main(void) { return 42; }
