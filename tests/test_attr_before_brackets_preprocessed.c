// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDOUT: int a \[\[gnu::aligned\(64\)\]\] \[3\];
// CCCC_EXPECT_STDOUT: int b __attribute__\(\(aligned\(64\)\)\);
// CCCC_EXPECT_STDOUT: int c \[\[maybe_unused\]\] \[\[gnu::aligned\(8\)\]\] \[3\];
// CCCC_EXPECT_STDOUT: \[2\] \[\[gnu::unused\]\] \[\[gnu::unused\]\] \[3\];
// No host compiler takes `__attribute__` between a name and its brackets.
int a [[gnu::aligned(64)]] [3];
int b [[gnu::aligned(64)]];
int c [[maybe_unused]] [[gnu::aligned(8)]] [3];
int d[2] [[gnu::unused]] [[gnu::unused]] [3];

int main(void) {
    return 42;
}
