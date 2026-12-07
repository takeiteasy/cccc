// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid hex escape sequence
#if '\x'
#endif
int main(void) {
    return 42;
}
