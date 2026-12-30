// CCCC_FLAGS: --testing
// The inferred return type of a block, and the values it captures.
#include <cccc/testing.h>

#pragma cccc suite begin "block_values"

static int captures(float fp, double dp, _Float16 hp) {
    float f = 2.5f;
    double d = -1.5;
    _Float16 h = 0.5f16;
    long double l = 3.25L;
    _Complex float c = 4.0f;
    const double cd = 6.5;
    int i = -7;
    double (^sum)(void) = ^double{ return f + d * 2 + h + l + (double)c + cd + i; };
    double (^params)(void) = ^double{ return fp + dp + hp; };
    float (^bare)(void) = ^{ return f; };
    double nested(void) { return ^{ return d + fp; }(); }
    double (^outer)(void) = ^{ return ^{ return d; }() + ^{ return f; }(); };
    d = 100;
    f = 100;
    AssertEq(sum() == 6.75, 1);
    AssertEq(params() == 7, 1);
    AssertEq(bare() == 2.5f, 1);
    AssertEq(nested() == 101, 1);
    AssertEq(outer() == 1, 1);
    return i;
}

[[cccc::test]]
void test_floating_captures(void) {
    AssertEq(captures(1, 2, 4), -7);
    double q = __builtin_nan("");
    AssertEq(^{ return q != q; }(), 1);
}

#pragma cccc suite end
