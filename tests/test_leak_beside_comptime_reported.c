// CCCC_EXPECT_LEAK: deliberate -- a real leak must be reported beside the compile-time blocks
// CCCC_NATIVE_SKIP: VM-only leak detection
// CCCC_FLAGS: -1
// CCCC_EXPECT_STDOUT: ^1 allocation\(s\) not freed
#include <cccc/checked.h>
#include <stdlib.h>
int main(void) {
    char *p = malloc(24);
    return p ? 42 : 1;
}
