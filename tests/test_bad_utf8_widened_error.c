// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
const void *s = "ÿ" u"a";
int main(void) {
    return 42;
}
