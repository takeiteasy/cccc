// CCCC_FLAGS: --testing --std=c89 -Wpedantic
// CCCC_EXPECT_STDOUT: ^ok 1 - asserts
// CCCC_REJECT_STDERR: long long
#include <cccc/testing.h>
[[cccc::test]] void asserts(void) {
    AssertEq(1, 1);
}
