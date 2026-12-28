// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator precedence must be from 10 to 140

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, 200)]]
static int f(int, int);
int main(void) { return 42; }
