// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=uaf-keep
// CCCC_EXPECT_STDOUT: USE-AFTER-FREE DETECTED
// A stale pointer is caught although a block of the same size was allocated
// since.
#include <stdlib.h>

int main(void) {
    int *stale = malloc(sizeof(int) * 10);
    *stale     = 42;
    free(stale);
    int *fresh = malloc(sizeof(int) * 10);
    *fresh     = 100;
    return *stale;
}
