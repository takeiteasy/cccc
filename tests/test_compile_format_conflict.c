// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --emit=lowered -c
// CCCC_EXPECT_STDERR: -c, -S and --emit=lowered cannot be combined

int main(void) {
    return 42;
}
