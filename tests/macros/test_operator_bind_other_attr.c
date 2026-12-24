// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '__cccc_compare' takes only

[[noreturn]] __cccc_compare;
int main(void) { return 42; }
