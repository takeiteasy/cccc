// -E keeps the __typeof__ and __typeof spellings, which every -std accepts.
// CCCC_FLAGS: --std=c11 --emit=preprocessed
// CCCC_EXPECT_STDOUT: __typeof__\(y\) z;
// CCCC_EXPECT_STDOUT: __typeof\(y\) w;
// CCCC_REJECT_STDOUT: [^_]typeof\(
int y;
__typeof__(y) z;
__typeof(y) w;
int main(void) {
    return 42;
}
