// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'first'
// CCCC_EXPECT_STDERR: undefined variable 'second'
// CCCC_EXPECT_STDERR: ^2 errors generated
//
// Errors in the elements of an array of unknown size are reported once.

int main(void) {
    int a[] = {first, [3] = second};
    return a[0];
}
