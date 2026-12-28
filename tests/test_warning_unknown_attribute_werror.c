// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -Werror=unknown-attributes
// CCCC_EXPECT_STDERR: error: 'cold' is not a standard attribute; write \[\[gnu::cold\]\] \[-Wunknown-attributes\]
[[cold]] int main(void) {
    return 42;
}
