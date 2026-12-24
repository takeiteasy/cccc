// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<=>" is already defined

#include <cccc/operators.h>
[[cccc::operator("<=>", infix, 100)]] __cccc_compare;
int main(void) { return 42; }
