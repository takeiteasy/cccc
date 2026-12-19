// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid hex escape sequence
#define U "\x"
const char *s = U;
int main(void) {
    return 42;
}
