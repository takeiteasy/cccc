// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// CCCC_FLAGS: -fthread-safety
// A cast that strips _Atomic warns, in a macro or an argument too. Those inside
// <stdatomic.h>'s own macros do not.
// CCCC_EXPECT_STDERR: atomic_mix\.c:20:
// CCCC_EXPECT_STDERR: atomic_mix\.c:21:
// CCCC_EXPECT_STDERR: atomic_mix\.c:22:
// CCCC_REJECT_STDERR: atomic_mix\.c:1[6-9]:
#include <stdatomic.h>

#define PLAIN(p) ((int *)(p))

_Atomic int x = 0;

int main(void) {
    atomic_store(&x, 1);
    atomic_fetch_add(&x, 1);
    int expected = 2;
    atomic_compare_exchange_strong(&x, &expected, 40);
    int *p = (int *)&x;
    *PLAIN(&x) += 1;
    atomic_fetch_add((int *)&x, 1);
    return *p;
}
