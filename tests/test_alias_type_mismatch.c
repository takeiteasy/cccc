// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: alias 'y' and 'x' have different types
long       x;
extern int y __attribute__((alias("x")));

int main(void) {
    return y;
}
