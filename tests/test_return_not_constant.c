// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --testing
// CCCC_EXPECT_STDERR: return= operand is not an integer, floating or null pointer constant expression

#include <cccc/testing.h>
int answer(void);

[[cccc::test(return = answer())]]
int test_call_is_not_constant(void) {
    return 42;
}
