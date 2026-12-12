// CCCC_NATIVE_SKIP: format checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=format
// CCCC_EXPECT_STDOUT: FORMAT STRING ERROR
// CCCC_EXPECT_STDOUT: unknown conversion '%y'
#include <stdio.h>

int main(void) {
    int c = 0;
    (void)c;
    printf("%y", 1);
    return 42;
}
