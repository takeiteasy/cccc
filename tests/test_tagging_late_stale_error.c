// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=tagging
// More than the 1 MiB that uaf holds back is freed before the stale read.
#include <stdlib.h>

int main(void) {
    char *p = malloc(16);
    free(p);
    for (int i = 0; i < 64; i++)
        free(malloc(1 << 16));
    // An impossible request takes nothing back.
    if (malloc((size_t)1 << 40))
        return 1;
    return p[0] ? 1 : 42;
}
