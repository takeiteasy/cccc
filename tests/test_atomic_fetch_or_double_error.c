// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: atomic fetch-and-or on an unsupported type
#include <stdatomic.h>

int main(void) {
    _Atomic double d = 1;
    atomic_fetch_or(&d, 1);
    return 42;
}
