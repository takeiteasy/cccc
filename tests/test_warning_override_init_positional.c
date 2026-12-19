// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of element \[1\]
// CCCC_EXPECT_STDERR: ^1 warning generated
// CCCC_REJECT_STDERR: warnings generated

int main(void) {
    int a[3] = {[1] = 5, [0] = 1, 2};
    return a[1] == 2 ? 42 : 1;
}
