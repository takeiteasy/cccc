// CCCC_NATIVE_SKIP: VM-only leak detection
// CCCC_EXPECT_LEAK: deliberate
// CCCC_FLAGS: --safety=leaks
// CCCC_EXPECT_STDOUT: 2 allocation\(s\) not freed
// CCCC_EXPECT_STDOUT: 8 bytes
// CCCC_EXPECT_STDOUT: 24 bytes
// CCCC_REJECT_STDOUT: 16 bytes
// Only live user blocks are listed: freed blocks and blocks reused after a
// free are not.
#include <stdlib.h>

int main(void) {
    void *a = malloc(8);
    void *b = malloc(16);
    free(b);
    void *c = malloc(24);
    (void)a;
    (void)c;
    return 42;
}
