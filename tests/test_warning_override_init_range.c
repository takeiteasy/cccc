// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of element \[0\]
// CCCC_EXPECT_STDERR: ^2 warnings generated

int main(void) {
    int a[3] = {[0 ... 1] = 1, [0 ... 2] = 2};
    return a[0] == 2 ? 42 : 1;
}
