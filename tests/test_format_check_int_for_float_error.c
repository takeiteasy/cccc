// CCCC_NATIVE_SKIP: format checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=format
// CCCC_EXPECT_STDOUT: FORMAT STRING ERROR
// CCCC_EXPECT_STDOUT: '%f' is given an integer or pointer argument
#include <stdio.h>

int main(void) {
    int c = 0;
    (void)c;
    printf("%f", 1);
    return 42;
}
