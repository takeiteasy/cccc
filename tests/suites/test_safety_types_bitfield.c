// CCCC_FLAGS: --testing --safety=types
// CCCC_NATIVE_SKIP: --safety is VM-only
// Writing a bit-field does not change the type of the members its container
// overlaps.
#include <cccc/testing.h>

struct S {
    unsigned low : 5;
    _Bool    on;
    short    s;
};

static int read_all(struct S *p) { return p->on + p->s + p->low; }

[[cccc::test]]
void neighbours(void) {
    static struct S g;
    struct S       *p = &g;
    p->on  = 1;
    p->s   = 30;
    p->low = 11;
    AssertEq(read_all(p), 42);
}
