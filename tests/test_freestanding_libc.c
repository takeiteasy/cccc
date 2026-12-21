// CCCC_FLAGS: -ffreestanding
// CCCC_NATIVE_SKIP: the host linker supplies library functions
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined function: getpid
#include <unistd.h>

int main(void) {
    return getpid() > 0 ? 0 : 1;
}
