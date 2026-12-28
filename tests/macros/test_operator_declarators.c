// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: binds one function; declare it alone

#include <cccc/operators.h>

[[cccc::operator("<!>", infix, 105)]]
int f(int, int), g(int, int);
int main(void) { return 42; }
