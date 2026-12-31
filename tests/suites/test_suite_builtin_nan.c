// CCCC_FLAGS: --testing

// Suite: the number in a NaN, in code, in initializers and through calls.

#include <cccc/testing.h>
#include <string.h>
#pragma cccc suite begin "builtin_nan"

static unsigned bits32(const float *f) {
    unsigned u;
    memcpy(&u, f, sizeof u);
    return u;
}
static unsigned long long bits64(const double *d) {
    unsigned long long u;
    memcpy(&u, d, sizeof u);
    return u;
}

#define FLOAT(e, want)                                                         \
    do {                                                                       \
        float        local  = e;                                               \
        static float global = e;                                               \
        AssertEq((long)bits32(&local), (long)want);                            \
        AssertEq((long)bits32(&global), (long)want);                           \
    } while (0)
#define DOUBLE(e, want)                                                        \
    do {                                                                       \
        double        local  = e;                                              \
        static double global = e;                                              \
        AssertEq((long)bits64(&local), (long)want);                            \
        AssertEq((long)bits64(&global), (long)want);                           \
    } while (0)

[[cccc::test]] void test_quiet(void) {
    FLOAT(__builtin_nanf("0x123"), 0x7fc00123);
    FLOAT(__builtin_nanf(""), 0x7fc00000);
    DOUBLE(__builtin_nan("0x123"), 0x7ff8000000000123);
    DOUBLE(__builtin_nan(""), 0x7ff8000000000000);
}
[[cccc::test]] void test_bases(void) {
    DOUBLE(__builtin_nan("017"), 0x7ff800000000000f);
    DOUBLE(__builtin_nan("0b101"), 0x7ff8000000000005);
    DOUBLE(__builtin_nan("19"), 0x7ff8000000000013);
    DOUBLE(__builtin_nan("0XaBcD"), 0x7ff800000000abcd);
    DOUBLE(__builtin_nan("0"), 0x7ff8000000000000);
}
[[cccc::test]] void test_too_large(void) {
    FLOAT(__builtin_nanf("0xffffffff"), 0x7fffffff);
    DOUBLE(__builtin_nan("0xffffffffffffffff"), 0x7fffffffffffffff);
    DOUBLE(__builtin_nan("0x5550000000000000001"), 0x7ff8000000000001);
}
[[cccc::test]] void test_signaling(void) {
    FLOAT(__builtin_nansf("1"), 0x7f800001);
    FLOAT(__builtin_nansf(""), 0x7fa00000);
    DOUBLE(__builtin_nans("0x123"), 0x7ff0000000000123);
    DOUBLE(__builtin_nans(""), 0x7ff4000000000000);
}
[[cccc::test]] void test_converted(void) {
    DOUBLE((double)__builtin_nanf("1"), 0x7ff8000020000000);
    FLOAT((float)__builtin_nan("0x20000000"), 0x7fc00001);
}
[[cccc::test]] void test_literal_in_parts(void) {
#define NUMBER "23"
    DOUBLE(__builtin_nan("0x1" NUMBER), 0x7ff8000000000123);
    DOUBLE(__builtin_nan(("0x123")), 0x7ff8000000000123);
}
[[cccc::test]] void test_long_double(void) {
    static long double global = __builtin_nanl("0x123");
    long double        local  = __builtin_nanl("0x123");
    AssertTrue(local != local);
    AssertTrue(global != global);
}

union bits {
    unsigned u;
    float    f;
};
static union bits  one  = {.f = __builtin_nanf("0x77")};
static const float many[] = {1, __builtin_nanf("5"), __builtin_nansf("6")};

[[cccc::test]] void test_in_aggregates(void) {
    AssertEq((long)one.u, 0x7fc00077);
    AssertEq((long)bits32(&many[1]), 0x7fc00005);
    AssertEq((long)bits32(&many[2]), 0x7f800006);
}

[[cccc::test]] void test_run_time_string(void) {
    const char *number = "0x123";
    double      d      = __builtin_nan(number);
    float       f      = __builtin_nanf(number);
    AssertEq((long)bits64(&d), 0x7ff8000000000123);
    AssertEq((long)bits32(&f), 0x7fc00123);
    AssertTrue(__builtin_nanl(number) != 0);
}
[[cccc::test]] void test_argument_runs_once(void) {
    int    runs = 0;
    double d    = __builtin_nan(({ runs++; again: if (runs < 2) { runs++; goto again; } "1"; }));
    AssertTrue(d != d);
    AssertEq(runs, 2);
}
[[cccc::test]] void test_not_a_number(void) {
    double d = __builtin_nan("xyz");
    AssertTrue(d != d);
}

#pragma cccc suite end
