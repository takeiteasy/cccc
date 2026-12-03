// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: not its associativity

static int f(int a, int b) { return a - b; }
[[cccc::operator("<!>", infix, above("<"), f)]];
int main(void) { return 42; }
