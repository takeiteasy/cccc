// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
int c = L'ÿ';
int main(void) {
    return 42;
}
