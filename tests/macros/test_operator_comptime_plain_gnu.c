// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a comptime function takes

#include <cccc/operators.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
__attribute__((operator("<!>", prefix)))
Node *f(Node *a) { return a; }
int main(void) { return 42; }
