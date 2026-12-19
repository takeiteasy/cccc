// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: = two\(x, bump\(\)\)
// CCCC_EXPECT_STDOUT: __auto_type __cccc_s[0-9]+ = x; two\(__cccc_s[0-9]+, x = 5\)
// A local nothing else writes stays in place; one that is written is held.
static int g;
static int bump(void) { return g += 10; }
static int two(int a, int b) { return a * 10 + b; }

int main(void) {
    int x = 1;
    int a = two(x, bump());
    int b = two(x, x = 5);
    return a + b;
}
