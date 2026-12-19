// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected 'push\(default\|hidden\|internal\|protected\)' or 'pop'
#pragma GCC visibility push(secret)
int main(void) {
    return 42;
}
