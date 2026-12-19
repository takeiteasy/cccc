// CCCC_FLAGS: --std=c11 --emit=preprocessed
// CCCC_EXPECT_STDOUT: __attribute__\(\(warn_unused_result\)\) int f\(void\);
// CCCC_EXPECT_STDOUT: __attribute__\(\(packed\)\) struct S
// CCCC_REJECT_STDOUT: \[\[nodiscard\]\]
[[nodiscard]] int f(void);
__attribute__((packed)) struct S {
    int x;
};
int main(void) {
    return 42;
}
