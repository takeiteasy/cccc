// A later attribute with arguments is not taken for the function's name.
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDOUT: ^ok 1 - bracketed
// CCCC_EXPECT_STDOUT: ^ok 2 - shorthand
#include <cccc/testing.h>
[[cccc::test]]
[[deprecated("x")]]
__attribute__((unused))
void bracketed(void) {
}

@test
@deprecated("x")
@maybe_unused
void shorthand(void) {
}
