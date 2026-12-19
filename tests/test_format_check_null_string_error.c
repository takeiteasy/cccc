// CCCC_NATIVE_SKIP: format checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=format
// CCCC_EXPECT_STDOUT: FORMAT STRING ERROR
// CCCC_EXPECT_STDOUT: '%s' is given a NULL pointer
#include <stdio.h>

int main(void) {
    int c = 0;
    (void)c;
    printf("%s", (char *)0);
    return 42;
}
