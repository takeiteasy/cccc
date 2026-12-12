// CCCC_NATIVE_SKIP: format checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=format
// CCCC_EXPECT_STDOUT: FORMAT STRING ERROR
// CCCC_EXPECT_STDOUT: '%d' is given a floating-point argument
#include <stdio.h>

int main(void) {
    int c = 0;
    (void)c;
    printf("%d", 1.5);
    return 42;
}
