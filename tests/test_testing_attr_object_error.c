// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: a test must be a function
#include <cccc/testing.h>

[[cccc::test]]
int t;
