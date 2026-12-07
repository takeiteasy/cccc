// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid hex escape sequence
int c = '\x';
int main(void) {
    return 42;
}
