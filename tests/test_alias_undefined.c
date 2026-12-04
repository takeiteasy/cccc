// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: alias 'f' of undefined symbol 'nope'
int f(void) __attribute__((alias("nope")));

int main(void) {
    return 42;
}
