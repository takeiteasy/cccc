// CCCC_FLAGS: -Wexcess-init
// CCCC_EXPECT_STDERR: excess elements in char array initializer.*\[-Wexcess-init\]
//
// Values after a braced string literal are dropped with a warning.

int main(void) {
    char s[] = {"abc", "de"};
    return sizeof s == 4 && s[0] == 'a' ? 42 : 1;
}
