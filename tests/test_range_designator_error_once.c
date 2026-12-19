// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'nope'
// CCCC_EXPECT_STDERR: ^1 error generated\.
//
// The value under a range designator is parsed once, so its error is reported
// once, with no follow-on from the static initializer.

int a[4] = {[0 ... 2] = nope};

int main(void) {
    return a[0];
}
