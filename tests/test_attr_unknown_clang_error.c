// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: 'bogus' is not supported
// The `clang::` scope.
[[clang::bogus]] int x;

int main(void) {
    return 42;
}
