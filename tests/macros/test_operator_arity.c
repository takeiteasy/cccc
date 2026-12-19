// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" needs a function of 2 parameters

[[cccc::operator("<!>", infix, 100)]]
int f(int);
int main(void) { return 42; }
