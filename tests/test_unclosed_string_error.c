// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unclosed string literal
char *s = "abc;
int main(void) {
    return 42;
}
