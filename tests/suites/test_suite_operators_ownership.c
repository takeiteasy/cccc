#include <cccc/operators.h>
#include <cccc/safec.h>
#include <cccc/testing.h>
#include <stdlib.h>

typedef struct {
    int n;
} Box;
typedef struct {
    int *@owned p;
} Owner;

@operator("<<")
int keep(Box b, int *@owned p) {
    int n = *p;
    free(p);
    return b.n + n;
}

@operator("+")
int second(Box b, int *@array @count(2) p) { return b.n + p[1]; }

static Owner make(int n) {
    Owner o = {malloc(sizeof(int))};
    if (!o.p)
        abort();
    *o.p = n;
    return o;
}

static int drop(Owner o) {
    int n = *o.p;
    free(o.p);
    return n;
}

@operator("+")
Owner join(Owner a, Owner b) { return make(drop(a) + drop(b)); }

[[cccc::test]] void test_owned_parameter(void) {
    int *@owned p = malloc(sizeof(int));
    if (!p)
        abort();
    *p = 2;
    AssertEq((Box){40} << p, 42);
}

[[cccc::test]] void test_count_parameter(void) {
    int two _Checked[2] = {1, 2};
    AssertEq((Box){40} + two, 42);
}

[[cccc::test(exit_code = 255)]] void test_count_too_small(void) {
    int one _Checked[1] = {1};
    (void)((Box){40} + one);
}

[[cccc::test]] void test_owning_operands(void) {
    Owner sum = make(1) + make(2);
    sum += make(3);
    AssertEq(drop(sum), 6);
}
