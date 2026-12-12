// CCCC_NATIVE_SKIP: VM-only leak detection
// CCCC_FLAGS: --safety=leaks
// CCCC_REJECT_STDOUT: MEMORY LEAK
#include <stdlib.h>

int main(void) {
    for (int i = 1; i < 50; i++)
        free(malloc((size_t)i * 8));
    return 42;
}
