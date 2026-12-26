// CCCC_FLAGS: --testing --safety=provenance,arith
// CCCC_NATIVE_SKIP: --safety is VM-only
// What `&x` records for --safety=arith belongs to the frame that owns x.
#include <cccc/testing.h>

static void touch(long *p) { *p += 1; }

static void record(int depth) {
    long a = 0, b = 0, c = 0, d = 0;
    touch(&a), touch(&b), touch(&c), touch(&d);
    if (depth)
        record(depth - 1);
}

[[cccc::test]]
void array_where_a_frame_was(void) {
    record(8);
    long a[32], *p = a, total = 0;
    for (int i = 0; i < 32; i++)
        p[i] = 1;
    for (long *q = a; q < a + 32; q += 2)
        total += *q;
    AssertEq(total, 16);
}

[[cccc::test]]
void end_of_an_array_beside_a_local(void) {
    long arr[4] = {1, 2, 3, 4}, x = 0;
    touch(&x);
    long *e = arr + 4;
    e--;
    AssertEq(*e, 4);
}

[[cccc::test]]
void end_of_an_array_after_a_local(void) {
    long x = 0, arr[4] = {1, 2, 3, 4};
    touch(&x);
    long *e = arr + 4;
    e--;
    AssertEq(*e, 4);
}
