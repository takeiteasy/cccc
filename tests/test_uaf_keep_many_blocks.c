// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=uaf-keep
// CCCC_EXPECT_STDOUT: USE-AFTER-FREE DETECTED
// The first of several blocks freed in turn is still known to be freed.
#include <stdlib.h>

int main(void) {
    int *stale[3];
    for (int i = 0; i < 3; i++) {
        stale[i]  = malloc(sizeof(int) * 10);
        *stale[i] = i;
        free(stale[i]);
    }
    int *fresh = malloc(sizeof(int) * 10);
    *fresh     = 40;
    return *stale[0];
}
