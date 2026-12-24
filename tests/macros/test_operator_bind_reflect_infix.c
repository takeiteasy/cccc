// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: __cccc_reflect can only be a prefix operator

[[cccc::operator("<!>", infix, 100)]] __cccc_reflect;
int main(void) { return 42; }
