// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: token quote outside a comptime function
int main(void) {
    `a`;
    return 42;
}
