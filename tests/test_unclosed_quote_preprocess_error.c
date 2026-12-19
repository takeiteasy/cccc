// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDERR: unclosed char literal
int main(void) {
    return 42;
}
don't
