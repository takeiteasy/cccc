// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a spelling is made of the characters

static int f(int a, int b) { return a - b; }
[[cccc::operator("@", infix, 100)]]
static int f(int, int);
int main(void) { return 42; }
