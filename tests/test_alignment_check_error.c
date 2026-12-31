// CCCC_NATIVE_SKIP: alignment checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=alignment
// CCCC_EXPECT_STDOUT: ALIGNMENT ERROR
// CCCC_EXPECT_STDOUT: Required alignment: 4 bytes
// CCCC_LEAKS_KEEP_VM_HEAP
#include <stdlib.h>

int main(void) {
    char *buf = malloc(16);
    int  *p   = (int *)(buf + 1); // not 4-aligned
    *p        = 7;
    free(buf);
    return 42;
}
