// A test of a value over 64 bits keeps the operands and arguments around it.
#include <cccc/testing.h>

typedef __int128              i128;
typedef unsigned _BitInt(100) u100;

static int three(int a, int b, int c) { return a * 100 + b * 10 + c; }
static double add(double a, double b, double c) { return a * 100 + b * 10 + c; }
static int two(void) { return 2; }

struct Wide { i128 m; };

@test void as_argument(void) {
    volatile i128 zero = 0, big = (i128)1 << 70;
    volatile u100 none = 0, top = (u100)1 << 90;
    volatile int  t = 2, x = 3;
    AssertEq(three(t, !zero, x), 213);
    AssertEq(three(t, !big, x), 203);
    AssertEq(three(t, !none, x), 213);
    AssertEq(three(t, !!top, x), 213);
    AssertEq(three(t, big ? 4 : 5, x), 243);
    AssertEq(three(t, zero ? 4 : 5, x), 253);
    AssertEq(three(t, zero && x, x), 203);
    AssertEq(three(t, x && big, x), 213);
    AssertEq(three(t, zero || top, x), 213);
    AssertEq(three(t, x - 3 || none, x), 203);
    AssertEq(three(two(), !zero, two()), 212);
    AssertEq(three(t, (big, !zero), x), 213);
    AssertTrue(add(t, !zero, x) == 213);
    AssertTrue(add(t, big ? 1.5 : 2.5, x) == 218);
}

@test void as_operand(void) {
    volatile i128 zero = 0, big = (i128)1 << 70;
    volatile int  t = 2, x = 3;
    int           a[2] = {10, 20};
    double        d = 1.5;
    AssertEq(t + !zero, 3);
    AssertEq(t * x + !zero + t, 9);
    AssertEq(t + (big ? 1 : 0) * x, 5);
    AssertEq(x - (!big ? 1 : x), 0);
    AssertTrue(d * 2 + !zero == 4);
    AssertTrue(d + (big ? 1.0 : 2.0) == 2.5);
    a[!zero] += !big ? 5 : 7;
    AssertEq(a[0], 10);
    AssertEq(a[1], 27);
    AssertEq(a[!big] + (t << !zero), 14);
}

@test void in_memory(void) {
    struct Wide   s = {(i128)1 << 100}, *p = &s;
    i128          list[2] = {0, (i128)1 << 64};
    volatile int  t = 2, x = 3;
    AssertEq(three(t, s.m ? 1 : 2, x), 213);
    AssertEq(three(t, !p->m, x), 203);
    AssertEq(three(t, list[1] && !list[0], x), 213);
    AssertEq(three(t, (list[0] ? list[0] : list[1]) != 0, x), 213);
}

@test void in_statements(void) {
    volatile i128 big = (i128)1 << 70;
    volatile int  t = 2, x = 3;
    AssertEq(three(t, ({ int r = 0; if (big) r = 4; r; }), x), 243);
    AssertEq(three(t, ({ int r = 0; for (i128 q = big; q; q = 0) r++; r; }), x),
             213);
    AssertEq(three(t, ({ int r = 0; i128 q = 0; do r++; while (q); r; }), x),
             213);
}
