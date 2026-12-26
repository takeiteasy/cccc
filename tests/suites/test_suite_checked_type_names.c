// CCCC_FLAGS: --testing
// Suite: a cast to a marked type name is checked like a cast to a typedef with
// those marks.

#include <cccc/checked.h>
#include <cccc/testing.h>

#define TRAPS [[cccc::test(exit_code = 255)]]

static int g[3] = {40, 1, 1};

static int at(int *p, int n, int i) {
    return ((int * @array @count(n))p)[i];
}

[[cccc::test(return = 42)]]
int test_cast_in_range(void) {
    return at(g, 3, 0) + at(g, 3, 1) + at(g, 3, 2);
}

TRAPS int test_cast_out_of_range(void) {
    return at(g, 3, 3);
}

TRAPS int test_cast_of_null_single(void) {
    int *volatile p = 0;
    return *(int * @single)p;
}

TRAPS int test_typeof(void) {
    typeof(int * @array @count(3)) p = g;
    volatile int i = 3;
    return p[i];
}

[[cccc::test(return = 42)]]
int test_unchecked_uses(void) {
    int *p = g;
    int  n = _Generic(p, int * @single: 42, default: 1);
    return sizeof(int * @single) == sizeof(int *) ? n : 2;
}
