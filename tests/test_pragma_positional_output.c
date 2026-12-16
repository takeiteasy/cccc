// The lowered C keeps `#pragma STDC` and loop hints where they apply, instead of hoisting them.
// CCCC_FLAGS: --emit=expanded
// CCCC_HOST_CC
// CCCC_EXPECT_STDOUT: ^_Pragma\("STDC FP_CONTRACT OFF"\)$
// CCCC_EXPECT_STDOUT: ^_Pragma\("STDC FP_CONTRACT DEFAULT"\)$
// CCCC_EXPECT_STDOUT: ^ +_Pragma\("STDC FP_CONTRACT ON"\)$
// CCCC_EXPECT_STDOUT: ^ +_Pragma\("GCC unroll 4"\)$
// CCCC_EXPECT_STDOUT: ^ +_Pragma\("clang loop vectorize\(enable\)"\)$
// CCCC_EXPECT_STDOUT: ^ +_Pragma\("unroll"\)$
// CCCC_REJECT_STDOUT: ^#pragma
// CCCC_REJECT_STDOUT: assume_nonnull
#pragma STDC FP_CONTRACT OFF
double precise(double x, double y, double z) { return x * y + z; }
#pragma STDC FP_CONTRACT DEFAULT
double fused(double x, double y, double z) { return x * y + z; }
#pragma clang assume_nonnull begin
int sum(int n) {
    int s = 0;
#pragma GCC unroll 4
    for (int i = 0; i < n; i++) s += i;
    {
#pragma STDC FP_CONTRACT ON
        s += 1;
    }
#pragma clang loop vectorize(enable)
    while (n-- > 0) s++;
#pragma unroll
    for (int i = 0; i < 2; i++) s++;
    return s;
}
#pragma clang assume_nonnull end
int main(void) {
    return precise(1, 2, 3) + fused(1, 2, 3) + sum(4) == 5 + 5 + 6 + 1 + 4 + 2 ? 42 : 1;
}
