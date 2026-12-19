// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: blocks cannot be nested

#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#pragma cccc comptime include <stddef.h>
#pragma cccc comptime end
int main(void) { return 42; }
