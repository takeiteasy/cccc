// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: 'exit_code' takes a whole number
#include <cccc/testing.h>

[[cccc::test(exit_code = -1)]]
void t(void) {}
