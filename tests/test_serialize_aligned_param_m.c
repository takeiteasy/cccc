// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: take\(Over __cccc_aligned_param_o\)
// CCCC_EXPECT_STDOUT: Over o = __cccc_aligned_param_o;
// An over-aligned by-value parameter is taken under a shim name and copied to
// an aligned local.
typedef struct {
    char c;
    _Alignas(32) int i;
} Over;

static int take(Over o) { return o.i; }

int main(void) {
    Over o = {1, 42};
    return take(o);
}
