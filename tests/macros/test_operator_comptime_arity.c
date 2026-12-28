// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" needs a function of 2 parameters

#include <cccc/operators.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(operator("<!>", infix, 105))]]
Node *f(Node *a) { return a; }
int main(void) { return 42; }
