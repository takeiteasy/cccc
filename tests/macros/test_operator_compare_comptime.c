// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: <=> is not available in comptime code

#include <cccc/operators.h>

[[cccc::comptime]]
Node *f(void) { return MakeIntLiteral(2 <=> 1); }
int main(void) { return f(); }
