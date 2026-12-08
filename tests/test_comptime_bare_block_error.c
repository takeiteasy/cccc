// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
[[cccc::comptime]] {}
int main(void) {
    return 42;
}
