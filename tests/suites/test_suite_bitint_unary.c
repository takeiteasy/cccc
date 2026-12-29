// - and ~ on a _BitInt keep its type and width, and constants wrap to it.
#include <cccc/testing.h>

typedef unsigned _BitInt(7)  u7;
typedef _BitInt(7)           s7;
typedef unsigned _BitInt(40) u40;

static_assert(-(u7)1 == 127);
static_assert(~(u7)127 == 0);
static_assert(~(u40)1 == 0xfffffffffe);
static_assert(-(u40)1 == 0xffffffffff);
static_assert(_Generic(-(u7)1, u7: 1, default: 0));
static_assert(_Generic(~(u7)1, u7: 1, default: 0));
static_assert(_Generic(-(s7)1, s7: 1, default: 0));

static_assert((u7)127 + (u7)1 == 0);
static_assert((u7)0 - (u7)1 == 127);
static_assert((u7)300 == 44);
static_assert((s7)100 == -28);

@test void complement(void) {
    volatile u7  a = 127, b = 1;
    volatile u40 c = 1;
    volatile s7  d = -64;
    AssertTrue(~a == 0);
    AssertTrue(~b / 2 == 63);
    unsigned long long r = ~b;
    AssertTrue(r == 126);
    r = ~c;
    AssertTrue(r == 0xfffffffffe);
    AssertTrue(~d == 63);
}

@test void negation(void) {
    volatile u7  a = 1, zero = 0;
    volatile u40 c = 1;
    volatile s7  d = 63;
    AssertTrue(-a == 127);
    AssertTrue(-a > 5);
    AssertTrue(-zero == 0);
    unsigned long long r = -c;
    AssertTrue(r == 0xffffffffff);
    int i = -a;
    AssertEq(i, 127);
    AssertTrue(-d == -63);
}
