// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: array designator index exceeds array bounds
// CCCC_EXPECT_STDERR: ^1 error generated
//
// A negative designator index is an error for an array of unknown size.

int main(void) {
    int a[] = {[-1] = 1};
    return a[0];
}
