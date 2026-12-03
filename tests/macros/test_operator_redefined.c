// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator "<!>" is already defined

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, 105, f)]];
[[cccc::operator("<!>", infix, 115, f)]];
int main(void) { return 42; }
