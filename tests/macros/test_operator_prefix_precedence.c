// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a prefix operator takes no precedence or associativity

#include <cccc/operators.h>

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", prefix, above("*"))]]
static int f(int, int);
int main(void) { return 42; }
