// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a word can only be a prefix operator

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
[[cccc::operator("minus", infix, 125)]]
static int f(int, int);
int main(void) { return 42; }
