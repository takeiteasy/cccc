// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a C precedence level is left associative

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, same("+"), none, f)]];
int main(void) { return 42; }
