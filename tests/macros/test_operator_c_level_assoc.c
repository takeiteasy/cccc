// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a C precedence level is left associative

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, same("+"), none)]]
static int f(int, int);
int main(void) { return 42; }
