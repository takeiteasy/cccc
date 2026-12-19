// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: two compatible types
int main(void) { return _Generic(0, signed char: 1, signed char: 2, default: 0); }
