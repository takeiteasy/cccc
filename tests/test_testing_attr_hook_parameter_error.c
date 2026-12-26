// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: a test hook takes no parameters
#include <cccc/testing.h>

[[cccc::test_teardown]]
void t(int i) { (void)i; }
