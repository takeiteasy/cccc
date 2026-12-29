// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "return" already has a meaning in C

#include <cccc/operators.h>

[[cccc::operator("return", prefix)]]
static int f(int a) { return a; }
int main(void) { return 42; }
