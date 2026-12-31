// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: --safety is VM-only

// Suite: --safety=float-cast, on from -3, stops at a float that doesn't fit the
// integer type.

#include <cccc/testing.h>
#pragma cccc suite begin "safety_float_cast"

static volatile double big = 5e9;

[[cccc::test(flags = "--safety=float-cast", exit_code = 255)]]
void test_int(void) {
    int x = big;
}
[[cccc::test(flags = "--safety=float-cast", exit_code = 255)]]
void test_unsigned(void) {
    unsigned char x = -big;
}
[[cccc::test(flags = "--safety=float-cast", exit_code = 255)]]
void test_float(void) {
    volatile float f = 300;
    signed char    x = f;
}
[[cccc::test(flags = "--safety=float-cast", exit_code = 255)]]
void test_nan(void) {
    long x = big * __builtin_nan("");
}
[[cccc::test(flags = "--safety=float-cast", exit_code = 255)]]
void test_int128(void) {
    __int128 x = big * 1e300;
}
[[cccc::test(flags = "-3", exit_code = 255)]]
void test_on_from_3(void) {
    int x = big;
}
[[cccc::test(flags = "-3 --safety=-float-cast")]]
void test_off_by_name(void) {
    int x = big;
    AssertEq(x, 2147483647);
}
[[cccc::test(flags = "--safety=float-cast")]]
void test_conversions_that_fit(void) {
    long     l = big;
    __int128 w = -big;
    _Bool    b = big;
    int      c = (int)(volatile double){3.9};
    (void)big;
    AssertTrue(l == 5000000000 && w == -5000000000 && b && c == 3);
}

#pragma cccc suite end
