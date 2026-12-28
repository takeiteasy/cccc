// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" is already defined

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, 105)]]
static int f(int, int);
[[cccc::operator("<!>", infix, 115)]]
static int f(int, int);
int main(void) { return 42; }
