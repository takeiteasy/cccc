// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: already has a meaning in C

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
[[cccc::operator("**", infix, above("*"))]]
static int f(int, int);
int main(void) { return 42; }
