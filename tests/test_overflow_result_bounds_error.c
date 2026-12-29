// EXPECT_RUNTIME_ERROR
// CCCC_FLAGS: -2
// CCCC_NATIVE_SKIP: --safety only exists in the VM
// CCCC_EXPECT_STDOUT: ARRAY BOUNDS ERROR
// The result of an overflow builtin is stored with the checks of `*r = v`.
#include <stdlib.h>

int main(void) {
    char *p = malloc(4);
    return __builtin_add_overflow(1L, 2L, (long *)p) ? 1 : 42;
}
