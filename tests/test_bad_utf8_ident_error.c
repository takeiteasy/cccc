// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
int aÿb;
int main(void) {
    return 42;
}
