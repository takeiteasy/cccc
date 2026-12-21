// CCCC_FLAGS: -ffreestanding
// CCCC_NATIVE_SKIP: the host linker supplies library functions
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined function: printf
#include <stdio.h>

int main(void) {
    printf("hello\n");
    return 0;
}
