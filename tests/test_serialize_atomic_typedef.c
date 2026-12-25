// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: _Atomic\(Num\) g_num
// CCCC_EXPECT_STDOUT: _Atomic\(Pair\) g_pairs\[2\]
typedef int Num;
typedef struct { int a, b; } Pair;
_Atomic Num g_num;
_Atomic Pair g_pairs[2];
int main(void) {
    g_num = 42;
    g_pairs[0] = (Pair){1, 2};
    return g_num;
}
