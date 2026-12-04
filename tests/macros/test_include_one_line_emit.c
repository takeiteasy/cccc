// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: must be a directive of its own

#pragma cccc emit begin
#pragma cccc shared include <stddef.h>
#pragma cccc emit end
int main(void) { return 42; }
