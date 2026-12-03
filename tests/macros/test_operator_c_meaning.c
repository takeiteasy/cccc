// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: already has a meaning in C

static int f(int a, int b) { return a - b; }
[[cccc::operator("**", infix, above("*"), f)]];
int main(void) { return 42; }
