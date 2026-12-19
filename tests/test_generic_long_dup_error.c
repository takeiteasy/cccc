// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: two compatible types
int main(void) { return _Generic(0L, long: 1, long: 2); }
