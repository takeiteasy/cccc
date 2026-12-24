// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: <=> does not associate; parenthesize

#include <cccc/operators.h>

int main(void) { return 1 <=> 2 <=> 3; }
