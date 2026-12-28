// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: belongs on a function declaration

#include <cccc/operators.h>

[[cccc::operator("<!>", infix, 105)]]
int x;
int main(void) { return 42; }
