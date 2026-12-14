// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --lowered -c
// CCCC_EXPECT_STDERR: -c and --lowered cannot be combined

int main(void) {
    return 42;
}
