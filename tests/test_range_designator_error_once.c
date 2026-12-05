// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'nope'
// CCCC_EXPECT_STDERR: ^2 errors generated\.
//
// The value under a range designator is parsed once, so its error is reported
// once: this one and the static initializer's.

int a[4] = {[0 ... 2] = nope};

int main(void) {
    return a[0];
}
