// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative tests are VM-only
#include <cccc/testing.h>
#include <stdatomic.h>

struct Pair { int a, b; };
struct Big { int a[10]; };

#pragma cccc suite begin "atomic value errors"

[[cccc::test(error = "incompatible types when assigning to type 'int*' from type 'double'")]]
void store_double_in_pointer(void) {
    int *_Atomic p;
    atomic_store(&p, 1.5);
}

[[cccc::test(error = "incompatible types when assigning to type 'struct Pair' from type 'struct Big'")]]
void store_wrong_struct(void) {
    _Atomic struct Pair p;
    struct Big b = {0};
    atomic_store(&p, b);
}

#pragma cccc suite end
