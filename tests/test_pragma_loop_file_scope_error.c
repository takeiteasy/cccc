// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a loop pragma applies to the loop after it
#pragma GCC unroll 4
int main(void) { return 42; }
