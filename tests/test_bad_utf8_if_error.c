// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
#if 'ÿ'
#endif
int main(void) {
    return 42;
}
