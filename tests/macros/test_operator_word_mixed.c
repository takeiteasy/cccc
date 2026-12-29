// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a spelling is one word, or made of the characters

#include <cccc/operators.h>

[[cccc::operator("not!", prefix)]]
static int f(int a) { return !a; }
int main(void) { return 42; }
