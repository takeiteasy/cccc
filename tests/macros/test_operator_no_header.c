// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: defining an operator needs #include <cccc/operators.h>

[[cccc::operator("<!>", infix, 105)]]
int f(int, int);
int main(void) { return 42; }
