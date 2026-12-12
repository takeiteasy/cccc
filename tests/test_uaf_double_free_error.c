// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=uaf
// CCCC_EXPECT_STDOUT: DOUBLE FREE
#include <stdlib.h>

int main(void) {
    char *p = malloc(32);
    free(p);
    free(p);
    return 42;
}
