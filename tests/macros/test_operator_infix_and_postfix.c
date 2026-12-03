// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be both infix and postfix

static int f(int a, int b) { return a - b; }
static int g(int a) { return a; }
[[cccc::operator("<!>", infix, 125, f)]];
[[cccc::operator("<!>", postfix, g)]];
int main(void) { return 42; }
