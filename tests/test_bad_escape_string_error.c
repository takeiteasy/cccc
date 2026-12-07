// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid hex escape sequence
const char *s = "\\x\x41\x";
int main(void) {
    return 42;
}
