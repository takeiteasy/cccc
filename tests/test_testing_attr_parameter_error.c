// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: a test takes no parameters
#include <cccc/testing.h>

[[cccc::test]]
void t(int i) { (void)i; }
