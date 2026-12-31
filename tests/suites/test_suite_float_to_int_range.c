// CCCC_FLAGS: --testing
// CCCC_SAFETY_OFF: float-cast -- it converts values that do not fit

// Suite: a float that doesn't fit the integer type becomes the nearest value
// that does, and NaN becomes 0, at run time and in constants.

#include <cccc/testing.h>
#include <complex.h>
#include <fenv.h>
#pragma cccc suite begin "float_to_int_range"

#define NAN_VALUE __builtin_nan("")

// The value of `x` in `type`, converted at run time from a double and a float
// and folded in a constant.
#define CONVERTS(type, x, want)                                                \
    do {                                                                       \
        volatile double d = (x);                                               \
        volatile float  f = (x);                                               \
        static type     c = (x), cast = (type)(x);                             \
        AssertTrue((type)d == (type)(want));                                   \
        AssertTrue((type)f == (type)(want));                                   \
        AssertTrue(c == (type)(want) && cast == (type)(want));                 \
    } while (0)

[[cccc::test]] void test_signed(void) {
    CONVERTS(signed char, 300.0, 127);
    CONVERTS(signed char, -300.0, -128);
    CONVERTS(short, 1e30, 32767);
    CONVERTS(short, -1e30, -32768);
    CONVERTS(int, 5e9, 2147483647);
    CONVERTS(int, -5e9, -2147483647 - 1);
    CONVERTS(long, 1e19, 9223372036854775807);
    CONVERTS(long, -1e19, -9223372036854775807 - 1);
    CONVERTS(int, NAN_VALUE, 0);
    CONVERTS(int, __builtin_inf(), 2147483647);
}
[[cccc::test]] void test_unsigned(void) {
    CONVERTS(unsigned char, 300.0, 255);
    CONVERTS(unsigned char, -1.0, 0);
    CONVERTS(unsigned short, 1e30, 65535);
    CONVERTS(unsigned, 5e9, 4294967295);
    CONVERTS(unsigned, -5e9, 0);
    CONVERTS(unsigned long, 1e30, 18446744073709551615ull);
    CONVERTS(unsigned long, 0x1p63, 1ull << 63);
    CONVERTS(unsigned long, -1.0, 0);
    CONVERTS(unsigned, NAN_VALUE, 0);
}
[[cccc::test]] void test_wide(void) {
    __int128 max = ((unsigned __int128)1 << 127) - 1;
    volatile double big = 1e300, nan = NAN_VALUE, minus = -5.0;
    AssertTrue((__int128)big == max && (__int128)-big == -max - 1);
    AssertTrue((unsigned __int128)big == ~(unsigned __int128)0);
    AssertTrue((unsigned __int128)minus == 0 && (__int128)minus == -5);
    AssertTrue((__int128)nan == 0);
    AssertTrue((_BitInt(100))big == max >> 28);
    static __int128 c = 1e300, low = -1e300;
    static unsigned __int128 u = -5.0;
    AssertTrue(c == max && low == -max - 1 && u == 0);
}
[[cccc::test]] void test_bit_precise(void) {
    volatile double big = 1e300;
    AssertTrue((_BitInt(12))big == 2047 && (_BitInt(12))-big == -2048);
    AssertTrue((unsigned _BitInt(12))big == 4095);
    AssertTrue((_BitInt(60))big == 576460752303423487);
}

enum plain { A, B };
enum small : unsigned char { X };
[[cccc::test]] void test_other_targets(void) {
    volatile double d = 5e9;
    AssertTrue((unsigned)(enum plain)-d == 0);
    AssertEq((int)(enum small)d, 255);
    AssertTrue((_Bool)d && (_Bool)0.5);
    struct { int s : 5; unsigned u : 5; } b;
    volatile double hundred = 100.0;
    b.s = hundred; // to int, which it fits, then cut to the bits
    b.u = hundred;
    AssertEq(b.s, 4);
    AssertEq(b.u, 4);
    static struct { int s : 5; unsigned u : 5; } fixed = {5e9, 100.0};
    AssertEq(fixed.s, -1);
    AssertEq(fixed.u, 4);
}
[[cccc::test]] void test_other_sources(void) {
    volatile _Float16 h = 60000;
    AssertEq((short)h, 32767);
    AssertTrue((__int128)h == 60000);
    volatile double _Complex z = CMPLX(5e9, 1.0);
    AssertEq((int)z, 2147483647);
    AssertTrue((__int128)z == 5000000000);
    static unsigned char c = (_Float16)300;
    static int           overflowed = (_Float16)70000.0;
    AssertEq(c, 255);
    AssertEq(overflowed, 2147483647);
}
[[cccc::test]] void test_assignments(void) {
    volatile double d = 5e9;
    int             i = 3, a[1] = {d};
    unsigned char   u = 5;
    i *= d;
    u -= 10.0;
    AssertEq(i, 2147483647);
    AssertEq(a[0], 2147483647);
    AssertEq(u, 0);
}
[[cccc::test]] void test_invalid_flag(void) {
    volatile double out = -129.0;
    feclearexcept(FE_ALL_EXCEPT);
    AssertEq((signed char)out, -128);
    AssertTrue(fetestexcept(FE_INVALID));
}

// The fraction goes first, so these fit, and raise nothing.
[[cccc::test]] void test_values_that_fit(void) {
    volatile double a = -128.9, b = -0.9, c = 255.9, d = 0x1p63, e = -0x1p63;
    feclearexcept(FE_ALL_EXCEPT);
    AssertEq((signed char)a, -128);
    AssertEq((unsigned char)b, 0);
    AssertEq((unsigned char)c, 255);
    AssertTrue((unsigned long)d == 1ul << 63);
    AssertTrue((long)e == -9223372036854775807 - 1);
    AssertTrue((unsigned __int128)b == 0);
    AssertTrue(!fetestexcept(FE_INVALID));
    (void)d;
}

#pragma cccc suite end
