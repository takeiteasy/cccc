// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: atomic_exchange: unsupported type
#include <stdatomic.h>

struct Pair { int a, b; };

int main(void) {
    _Atomic struct Pair p;
    struct Pair v = {1, 2};
    atomic_exchange(&p, v);
    return 42;
}
