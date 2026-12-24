// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: __cccc_compare can only be infix

[[cccc::operator("<!>", prefix)]] __cccc_compare;
int main(void) { return 42; }
