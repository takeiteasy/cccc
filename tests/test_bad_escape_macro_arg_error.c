// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid hex escape sequence
#define SAME(x) x
const char *s = SAME("\x");
int main(void) {
    return 42;
}
