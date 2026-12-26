// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: error: 'suite' is given twice
#include <cccc/testing.h>

[[cccc::test(suite = "a", suite = "b")]]
void t(void) {}
