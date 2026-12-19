// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: \(long\)1 \* \(\(long long\)sizeof\(max_align_t\)\)
// CCCC_EXPECT_STDOUT: / \(long\)\(\(long long\)sizeof\(max_align_t\)\)
// CCCC_EXPECT_STDOUT: gp = \(max_align_t \*\)&a\[2\]
// -m output steps over max_align_t by the host's signed sizeof.
#include <stddef.h>

max_align_t  a[4];
max_align_t *gp = &a[2];

int main(void) {
    max_align_t *p = a + 1;
    return (int)(gp - p) == 1 ? 42 : 1;
}
