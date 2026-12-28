// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" needs a function of 2 parameters

#include <cccc/operators.h>

[[cccc::operator("<!>", infix, 105)]]
int f(int);
int main(void) { return 42; }
