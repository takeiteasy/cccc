// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: concatenation of string
const void *s = u8"a" u"b";
int main(void) {
    return 42;
}
