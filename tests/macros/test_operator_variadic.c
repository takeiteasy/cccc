// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" needs a function of 1 parameter

#include <cccc/operators.h>

[[cccc::operator("<!>", prefix)]]
int f(int, ...);
int main(void) { return 42; }
