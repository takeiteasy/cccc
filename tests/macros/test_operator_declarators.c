// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: binds one function; declare it alone

[[cccc::operator("<!>", infix, 100)]]
int f(int, int), g(int, int);
int main(void) { return 42; }
