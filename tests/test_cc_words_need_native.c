// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --emit=expanded -- -lm
// CCCC_EXPECT_STDERR: words after -- go to the host compiler

int main(void) {
    return 42;
}
