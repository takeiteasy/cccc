// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'nope'
// CCCC_EXPECT_STDERR: ^1 error generated
//
// The same, for a variable length array.

int main(void) {
    int n    = 2;
    int a[n] = {1, nope};
    return a[0];
}
