// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
int c = u8'ÿ';
int main(void) {
    return 42;
}
