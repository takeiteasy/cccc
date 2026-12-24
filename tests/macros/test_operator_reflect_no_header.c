// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid operands to \^

struct P { int x; };
int main(void) { (void)^^P; return 42; }
