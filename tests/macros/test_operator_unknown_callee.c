// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator function 'missing' is not declared

[[cccc::operator("<!>", infix, 100, missing)]];
int main(void) { return 42; }
