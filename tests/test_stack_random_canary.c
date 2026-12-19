// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=stack-canaries,heap-canaries,random-canaries
// CCCC_EXPECT_STDOUT: HEAP CANARY CORRUPTED
// A random canary still detects an overrun, here of a heap block.
#include <stdlib.h>
#include <string.h>

int main(void) {
    char *p = malloc(16);
    memset(p, 'A', 24);
    free(p);
    return 42;
}
