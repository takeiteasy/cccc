// CCCC_NATIVE_SKIP: heap canaries are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=heap-canaries
// CCCC_EXPECT_STDOUT: HEAP CANARY CORRUPTED
// CCCC_EXPECT_STDOUT: Allocation size: 10 bytes
// CCCC_EXPECT_LEAK: the failed free leaves the block allocated
#include <stdlib.h>
#include <string.h>

int main(void) {
    char *p = malloc(10);
    memset(p, 1, 11); // one byte into the rear canary
    free(p);
    return 42;
}
