// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be both infix and postfix

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
static int g(int a) { return a; }
[[cccc::operator("<!>", infix, 125)]]
static int f(int, int);
[[cccc::operator("<!>", postfix)]]
static int g(int);
int main(void) { return 42; }
