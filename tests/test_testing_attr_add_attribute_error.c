// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: a test takes no parameters
#include <cccc/testing.h>

#include <cccc/reflection.h>

void t(int i) { (void)i; }

[[cccc::comptime]]
void mark(void) { AddAttribute(FindGlobal("t"), "cccc::test"); }
mark();
