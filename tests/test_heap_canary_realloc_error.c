// CCCC_NATIVE_SKIP: heap canaries are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=heap-canaries
// CCCC_EXPECT_STDOUT: HEAP CANARY CORRUPTED
// CCCC_EXPECT_LEAK: the failed realloc leaves the block allocated
#include <stdlib.h>
#include <string.h>

int main(void) {
    char *p = malloc(16);
    memset(p, 1, 17);
    p = realloc(p, 64);
    return 42;
}
