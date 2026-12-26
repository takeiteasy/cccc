// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: test_setup has no option 'onse'
#include <cccc/testing.h>

[[cccc::test_setup(onse)]]
void t(void) {}
