// CCCC_NATIVE_SKIP: VM-only safety check
// CCCC_FLAGS: -3 --safety=-uaf-keep
// Without uaf-keep a block is reused once 1 MiB more has been freed.
#include <stdint.h>
#include <stdlib.h>

int main(void) {
    uintptr_t first  = 0;
    int       reused = 0;
    for (int i = 0; i < 64; i++) {
        void *p = malloc(1 << 16);
        if (!first)
            first = (uintptr_t)p;
        else if ((uintptr_t)p == first)
            reused = 1;
        free(p);
    }
    return reused ? 42 : 1;
}
