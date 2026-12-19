// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
const void *s = u8"a" "ÿ";
int main(void) {
    return 42;
}
