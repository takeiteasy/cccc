// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator\(\.\.\.\) needs a function definition

#include <cccc/operators.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(operator("<!>", prefix))]]
Node *f(Node *a);
int main(void) { return 42; }
