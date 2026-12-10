// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: two compatible types
int main(void) { return _Generic(0LL, long *: 1, long long: 2, long long: 3); }
