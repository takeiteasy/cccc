// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -3
// A tail-called function that makes a nested call before a use-after-free is
// still reported as a controlled violation, not a host crash.
#include <stdlib.h>

static int g(int v) {
    return v;
}

static int touch(int *p) {
    int a = g(*p);
    free((void *)p);
    int b = *p;
    return a + b;
}

int main(void) {
    int *p = malloc(sizeof(int));
    *p     = 5;
    return touch(p);
}
