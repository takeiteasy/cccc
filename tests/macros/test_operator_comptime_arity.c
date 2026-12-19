// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" needs a function of 2 parameters

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(operator("<!>", infix, 100))]]
Node *f(Node *a) { return a; }
int main(void) { return 42; }
