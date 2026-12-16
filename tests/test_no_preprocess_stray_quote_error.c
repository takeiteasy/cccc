// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -fno-preprocess
// CCCC_EXPECT_STDERR: unclosed char literal
int c = 'a;
int main(void) {
    return 42;
}
