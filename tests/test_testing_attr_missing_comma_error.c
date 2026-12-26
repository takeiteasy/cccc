// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: expected ','
#include <cccc/testing.h>

[[cccc::test(suite = "a" name = "b")]]
void t(void) {}
