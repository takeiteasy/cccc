// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: 'timeout' takes a whole number
#include <cccc/testing.h>

[[cccc::test(timeout = "x")]]
void t(void) {}
