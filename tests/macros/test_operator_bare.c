// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: belongs on a function declaration

[[cccc::operator("<!>", infix, 100)]];
int main(void) { return 42; }
