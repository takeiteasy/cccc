// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: 'error' needs a value
#include <cccc/testing.h>

[[cccc::test(error)]]
void t(void) {}
