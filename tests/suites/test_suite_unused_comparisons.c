// A result nobody reads leaves later zeros alone.
#include <cccc/testing.h>

static float  f = 5;
static double d = 5;
static int    g;

#define ZERO_AFTER(expr)                                                       \
    do {                                                                       \
        g = 7;                                                                 \
        expr;                                                                  \
        g = 0;                                                                 \
        AssertEq(g, 0);                                                        \
    } while (0)

[[cccc::test]]
void float_comparisons(void) {
    ZERO_AFTER(f == 5);
    ZERO_AFTER(f != 1);
    ZERO_AFTER(f < 9);
    ZERO_AFTER(f <= 9);
    ZERO_AFTER(f > 1);
    ZERO_AFTER(f >= 1);
    ZERO_AFTER((_Bool)f);
}

[[cccc::test]]
void double_comparisons(void) {
    ZERO_AFTER(d == 5);
    ZERO_AFTER(d != 1);
    ZERO_AFTER(d < 9);
    ZERO_AFTER(d <= 9);
    ZERO_AFTER(d > 1);
    ZERO_AFTER(d >= 1);
    ZERO_AFTER((_Bool)d);
}

[[cccc::test]]
void conversions(void) {
    int x = 300, y = 2;
    ZERO_AFTER((signed char)x);
    ZERO_AFTER((unsigned short)x);
    ZERO_AFTER(x + y);
    ZERO_AFTER(x * 3);
    ZERO_AFTER((unsigned)x << 4);
    ZERO_AFTER((int)f);
    ZERO_AFTER((unsigned long)d);
}

// The comparison runs in a function, the zero is used by its caller.
static void compare(void) { f < 9; }

static int second(int a, int b) { return a * 10 + b; }

[[cccc::test]]
void zeros_in_the_caller(void) {
    compare();
    g       = 0;
    int sum = 0;
    for (int i = 0; i < 3; i++) {
        d > 1;
        sum += second(g, 0);
    }
    AssertEq(sum, 0);
}
