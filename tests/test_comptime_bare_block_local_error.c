// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
int main(void) {
    [[cccc::comptime]] {
        int x;
    }
    return 42;
}
