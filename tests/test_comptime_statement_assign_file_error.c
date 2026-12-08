// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
[[cccc::comptime]] x = 1;
int main(void) {
    return 42;
}
