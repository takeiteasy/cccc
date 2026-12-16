// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: __attribute__\(\(__pure__\)\) int reads
// CCCC_EXPECT_STDOUT: __attribute__\(\(__const__\)\) static int twice
// CCCC_EXPECT_STDOUT: __attribute__\(\(__malloc__\)\) void \*make
// CCCC_REJECT_STDOUT: \)\) (static )?int plain
// `pure`, `const` and `malloc` reach the host compiler.
int seen;

int reads(void) __attribute__((pure));
int reads(void) {
    return seen;
}
static __attribute__((const)) int twice(int a) {
    return a * 2;
}
__attribute__((malloc)) void *make(void) {
    return 0;
}
int plain(void) {
    return 0;
}

int main(void) {
    return reads() + twice(21) + plain() + (make() != 0);
}
