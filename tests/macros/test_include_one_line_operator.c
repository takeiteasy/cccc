// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: must be a directive of its own

_Pragma("cccc comptime include <stddef.h>")
int main(void) { return 42; }
