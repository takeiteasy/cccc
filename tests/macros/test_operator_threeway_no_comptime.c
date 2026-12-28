// CCCC_FLAGS: -fno-comptime
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: this runs a comptime function and -fno-comptime is set

#include <cccc/operators.h>

int main(void) { return 3 <=> 2; }
