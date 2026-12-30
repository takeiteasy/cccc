// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=uaf-keep
// CCCC_EXPECT_STDOUT: USE-AFTER-FREE DETECTED
// A member read through a stale struct pointer.
#include <stdlib.h>

struct Data {
    int value, count;
};

int main(void) {
    struct Data *stale = malloc(sizeof *stale);
    *stale             = (struct Data){42, 1};
    free(stale);
    struct Data *fresh = malloc(sizeof *fresh);
    *fresh             = (struct Data){100, 2};
    return stale->count;
}
