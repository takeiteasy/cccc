// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" needs a function of 1 parameter

[[cccc::operator("<!>", prefix)]]
int f(int, ...);
int main(void) { return 42; }
