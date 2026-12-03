// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator precedence must be from 10 to 140

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, 200, f)]];
int main(void) { return 42; }
