// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of element \[0\]
// CCCC_EXPECT_STDERR: ^1 warning generated
// CCCC_REJECT_STDERR: warnings generated

int main(void) {
    int a[2][2] = {[0][1] = 1, [0] = {2}};
    return a[0][0] == 2 && !a[0][1] ? 42 : 1;
}
