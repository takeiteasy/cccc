// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=uaf
// CCCC_EXPECT_STDOUT: USE-AFTER-FREE DETECTED
// Reading a block after free is reported while the block is still held back
// from reuse.
#include <stdlib.h>

int main(void) {
    int *p = malloc(16 * sizeof *p);
    p[3]   = 7;
    free(p);
    return p[3] + 35;
}
