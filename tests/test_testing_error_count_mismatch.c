// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative tests are VM-only
// CCCC_EXPECT_STDOUT: not ok 1 - wrong_count
// CCCC_EXPECT_STDERR: expected error_count = 99, got 1

#include <cccc/testing.h>

[[cccc::test(error = "undefined", error_count = 99)]]
void wrong_count(void) { undefined_name; }
