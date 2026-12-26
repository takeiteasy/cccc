// CCCC_FLAGS: --testing -3
// CCCC_NATIVE_SKIP: --safety is VM-only
// A dropped value is not a use of the variable.
#include <cccc/testing.h>

static int            g_int = 1;
static double         g_double;
static volatile int   g_volatile;
static int           *g_ptr;
static _Thread_local int g_tls;
static struct { int a; } g_struct;

[[cccc::test]]
void globals(void) {
    static int kept;
    (void)g_int, (void)g_double, (void)g_volatile, (void)g_ptr;
    (void)g_tls, (void)g_struct, (void)kept;
    g_int;
    AssertEq(g_int, 1);
}

[[cccc::test]]
void unset_locals(void) {
    int           i;
    double        d;
    volatile int  v;
    char         *p;
    struct { int a; } s;
    (void)i, (void)d, (void)v, (void)p, (void)s;
}
