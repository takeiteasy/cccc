// CCCC_FLAGS: --testing
// Scalar conversions that are valid.

#include <cccc/testing.h>
#include <dlfcn.h>

static int (^make_block(int k))(int) {
    return nullptr;
}

#pragma cccc suite begin "scalar_valid"

[[cccc::test(return = 42)]]
int test_allowed_conversions(void) {
    int    x = 1;
    int   *p = nullptr;
    bool   b = nullptr;
    bool   q = &x;
    double d = x;
    float  f = d;
    p        = &x;
    x        = f;
    (void)nullptr;
    return !b && q && p == &x && x == 1 && d == 1.0 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int test_equal_block_and_dl_types(void) {
    int (^(*factory)(int))(int)           = make_block;
    void *(*open_lib)(const char *, int)  = dlopen;
    void *(*find)(void *, const char *)   = dlsym;
    return factory && open_lib && find ? 42 : 1;
}

#pragma cccc suite end
