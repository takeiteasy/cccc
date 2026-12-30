// CCCC_NATIVE_SKIP: VM-only safety check
// CCCC_FLAGS: -3 --safety=-uaf
// Removing uaf turns the whole check off: a freed block is reused at once.
#include <stdint.h>
#include <stdlib.h>

int main(void) {
    void     *p     = malloc(16);
    uintptr_t first = (uintptr_t)p;
    free(p);
    p          = malloc(16);
    int reused = (uintptr_t)p == first;
    free(p);
    return reused ? 42 : 1;
}
