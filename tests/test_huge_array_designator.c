// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: array designator index exceeds array bounds
//
// An index that leaves no room for the length is an error for an array of
// unknown size.

int main(void) {
    int a[] = {[2147483647] = 1};
    return a[0];
}
