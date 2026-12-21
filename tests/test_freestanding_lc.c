// CCCC_FLAGS: -ffreestanding -lc
// CCCC_NATIVE_SKIP: the host linker supplies library functions
// CCCC_EXPECT_STDOUT: hello 3
// -lc asks for libc: its functions are visible again.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(void) {
    printf("hello %d\n", abs(-3));
    return getpid() > 0 ? 42 : 1;
}
