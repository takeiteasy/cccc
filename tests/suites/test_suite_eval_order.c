// CCCC_FLAGS: --testing
// The order of operands is the VM's, in native output under any host compiler.

#include <cccc/testing.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static char trace[64];
static int  g;
static int  v[4];

static int t(int x) {
    size_t n     = strlen(trace);
    trace[n]     = '0' + x;
    trace[n + 1] = 0;
    return x;
}

static int  bump(void) { return g += 10; }
static int  two(int a, int b) { return a * 10 + b; }
static int  three(int a, int b, int c) { return a * 100 + b * 10 + c; }
static int *slot(int i) {
    t(i);
    return v;
}

typedef int (*binfn)(int, int);
static binfn pick(void) {
    t(9);
    return two;
}

struct pair {
    int a, b;
};
static struct pair make_pair(int x) { return (struct pair){t(x), x}; }
static int         sum_pairs(struct pair p, struct pair q) {
    return p.a * 10 + q.a;
}

[[cccc::test]]
void call_arguments(void) {
    trace[0] = 0;
    AssertEq(three(t(1), t(2), t(3)), 123);
    AssertEq(strcmp(trace, "123"), 0);
    g = 1;
    AssertEq(two(g, bump()), 21);
}

[[cccc::test]]
void callee_before_arguments(void) {
    trace[0] = 0;
    AssertEq(pick()(t(1), t(2)), 12);
    AssertEq(strcmp(trace, "912"), 0);
    binfn fp = two;
    trace[0] = 0;
    AssertEq(fp(t(3), t(4)), 34);
    AssertEq(strcmp(trace, "34"), 0);
}

[[cccc::test]]
void binary_operands(void) {
    g = 1;
    AssertEq(g + bump(), 12);
    g = 1;
    AssertEq(bump() * 100 + g, 1111);
    g = 1;
    AssertEq(g < bump(), 1);
    trace[0] = 0;
    AssertEq(two(t(1), t(2)) + three(t(3), t(4), t(5)), 357);
    AssertEq(strcmp(trace, "12345"), 0);
}

[[cccc::test]]
void assignment_value_first(void) {
    trace[0] = 0;
    slot(1)[0] = t(2);
    AssertEq(strcmp(trace, "21"), 0);
    int i = 0;
    v[0] = v[1] = 0;
    v[i] = i++ + 5;
    AssertEq(v[0], 0);
    AssertEq(v[1], 5);
}

[[cccc::test]]
void compound_assignment(void) {
    g = 1;
    g += bump();
    AssertEq(g, 12);
    trace[0] = 0;
    v[1]     = 5;
    slot(1)[1] += t(2);
    AssertEq(v[1], 7);
    AssertEq(strcmp(trace, "12"), 0);
}

[[cccc::test]]
void conditional_operands_stay_put(void) {
    trace[0] = 0;
    int zero = 0;
    AssertEq(two(zero && t(1), t(2)), 2);
    AssertEq(strcmp(trace, "2"), 0);
    trace[0] = 0;
    AssertEq(two(zero ? t(3) : t(4), (t(5), t(6))), 46);
    AssertEq(strcmp(trace, "456"), 0);
}

[[cccc::test]]
void other_operand_types(void) {
    trace[0] = 0;
    AssertEq(sum_pairs(make_pair(1), make_pair(2)), 12);
    AssertEq(strcmp(trace, "12"), 0);

    struct {
        unsigned small : 3;
        char     c;
    } s = {7, 'a'};
    g   = 0;
    AssertEq(s.small + (bump() ? 1 : 0), 8);
    AssertEq(two(s.small, bump()), 90);

    _Atomic int a = 1;
    AssertEq(two(a, a++), 11);

    const char *str = "xy";
    int         i   = 0;
    AssertEq(two(str[i++], str[i++]), 'x' * 10 + 'y');

    int  w[2] = {1, 2};
    int *p    = w;
    AssertEq(two(*p++, *p++), 12);

    char buf[16];
    snprintf(buf, sizeof buf, "%d%c%d", t(1), s.c, t(2));
    AssertEq(strcmp(buf, "1a2"), 0);
}

struct holder {
    int a[2];
};
static struct holder make_holder(int x) {
    t(x);
    return (struct holder){{x, x + 1}};
}
static int second(int *p, int y) { return p[1] * 10 + y; }

[[cccc::test]]
void atomic_operands(void) {
    trace[0] = 0;
    __atomic_store_n(slot(1), t(2), __ATOMIC_SEQ_CST);
    AssertEq(strcmp(trace, "21"), 0);

    trace[0] = 0;
    int expected = 0;
    v[1]         = 0;
    __atomic_compare_exchange_n(slot(1), (t(2), &expected), t(3), 0,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    AssertEq(strcmp(trace, "123"), 0);

    trace[0] = 0;
    __atomic_exchange_n(slot(1), t(2), __ATOMIC_SEQ_CST);
    AssertEq(strcmp(trace, "12"), 0);

    trace[0] = 0;
    __atomic_fetch_add(slot(1), t(2), __ATOMIC_SEQ_CST);
    AssertEq(strcmp(trace, "12"), 0);
}

[[cccc::test]]
void block_call_arguments(void) {
    int (^add)(int, int) = ^(int a, int b) { return a * 10 + b; };
    trace[0]             = 0;
    AssertEq(add(t(1), t(2)), 12);
    AssertEq(strcmp(trace, "12"), 0);
    g = 1;
    AssertEq(add(g, bump()), 21);
}

[[cccc::test]]
void returned_struct_array(void) {
    trace[0] = 0;
    AssertEq(second(make_holder(1).a, t(5)), 25);
    AssertEq(strcmp(trace, "15"), 0);
}

[[cccc::test]]
void locals_nothing_else_writes(void) {
    int x = 1;
    AssertEq(two(x, x = 5), 15);
    int i = 0;
    AssertEq(two(i, i++), 0);
    int y = 2;
    AssertEq(two(y, ({ y = 3; y; })), 23);
    g = 1;
    AssertEq(two(x, bump()), 61);
}
