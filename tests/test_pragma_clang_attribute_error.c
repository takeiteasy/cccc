// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '#pragma clang attribute' is not supported
#pragma clang attribute push(__attribute__((cold)), apply_to = function)
int f(void) { return 42; }
#pragma clang attribute pop
int main(void) { return f(); }
