// EXPECT_RUNTIME_ERROR
// CCCC_FLAGS: -3
// CCCC_NATIVE_SKIP: --safety only exists in the VM
// CCCC_EXPECT_STDOUT: TEMPORAL SAFETY VIOLATION
// The result of an overflow builtin is stored with the checks of `*r = v`.
#include <stdlib.h>

int main(void) {
    char *p = malloc(8);
    free(p);
    return __builtin_add_overflow(1L, 2L, (long *)p) ? 1 : 42;
}
