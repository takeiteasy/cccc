// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of element \[1\]
// CCCC_EXPECT_STDERR: ^1 warning generated
// CCCC_REJECT_STDERR: warnings generated

int main(void) {
    char s[2][4] = {"abc", [0][1] = 'x'};
    return s[0][1] == 'x' ? 42 : 1;
}
