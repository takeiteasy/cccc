// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<=>" is already defined

#include <cccc/operators.h>
[[cccc::operator("<=>", infix, 100, none)]]
int f(int, int);
int main(void) { return 42; }
