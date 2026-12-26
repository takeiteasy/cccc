// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: test has no option 'bogus'
#include <cccc/testing.h>

[[cccc::test(bogus = 3)]]
void t(void) {}
