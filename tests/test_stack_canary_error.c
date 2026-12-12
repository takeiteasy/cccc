// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=stack-canaries
// CCCC_EXPECT_STDOUT: Stack canary corrupted
// Writing past the end of a local array overruns the canary below the frame's
// saved registers; the check at the function's exit reports it.
#include <string.h>

static void smash(char *dst, int n) {
    for (int i = 0; i < n; i++)
        dst[i] = 'A';
}

int main(void) {
    char buf[8];
    smash(buf, 16);
    return 42;
}
