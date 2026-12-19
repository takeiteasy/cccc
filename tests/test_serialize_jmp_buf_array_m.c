// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: long long \(\*q\)\[40\]
// CCCC_REJECT_STDOUT: jmp_buf
// -m output spells every jmp_buf use as long long[40]: <setjmp.h> is not replayed.
#include <setjmp.h>

jmp_buf b[2];
static jmp_buf *p = &b[1];

static jmp_buf *pick(jmp_buf *e) {
    return e;
}

int main(void) {
    jmp_buf *q = &b[0];
    typeof(b[0]) *t = &b[1];
    return (char *)&b[1] - (char *)&b[0] == (long)sizeof(jmp_buf) &&
                   pick(q) == &b[0] && p == t
               ? 42
               : 1;
}
