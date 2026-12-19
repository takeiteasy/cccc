// An optimize attribute is carried into the lowered C, guarded for hosts without it.
// CCCC_FLAGS: --emit=expanded
// CCCC_HOST_CC
// CCCC_EXPECT_STDOUT: __CCCC_OPTIMIZE\("O1"\) int f\(void\) \{
// CCCC_EXPECT_STDOUT: #if __has_attribute\(optimize\)
// CCCC_REJECT_STDOUT: ^__attribute__\(\(optimize
__attribute__((optimize("O1"))) int f(void) { return 1; }
int main(void) { return f() + 41; }
