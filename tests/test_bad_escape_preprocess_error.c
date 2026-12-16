// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDERR: invalid hex escape sequence
const char *s = "\x";
int main(void) {
    return 42;
}
