// CCCC_FLAGS: -Werror=format
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: format expects 1, call provides 2
#include <stdio.h>

const char text[] = "%d\n";

int main(void) {
    printf(text, 7, 8);
    return 42;
}
