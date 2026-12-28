// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "\^\^" already has a meaning

#include <cccc/operators.h>

[[cccc::operator("^^", prefix)]]
int f(int);
int main(void) { return 42; }
