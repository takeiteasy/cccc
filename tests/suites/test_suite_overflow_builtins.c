// __builtin_*_overflow and ckd_*: the exact result, wrapped to the result type.
#include <cccc/testing.h>
#include <limits.h>
#include <stdckdint.h>

typedef __int128          i128;
typedef unsigned __int128 u128;

#define I128_MAX ((i128)(~(u128)0 >> 1))
#define I128_MIN (-I128_MAX - 1)
#define U128_MAX (~(u128)0)

// Runs `a op b` into a T, which has to give `value` and `over`.
#define CHECK(T, op, a, b, over, value)                                        \
    do {                                                                       \
        __typeof__(a) x_ = (a);                                                \
        __typeof__(b) y_ = (b);                                                \
        struct {                                                               \
            T             r;                                                   \
            unsigned char after;                                               \
        } s_   = {.after = 77};                                                \
        int o_ = __builtin_##op##_overflow(x_, y_, &s_.r);                     \
        AssertEq(o_, over);                                                    \
        AssertTrue(s_.r == (T)(value));                                        \
        AssertEq(s_.after, 77);                                                \
    } while (0)

@test void mixed_signs(void) {
    CHECK(int, add, ULLONG_MAX, -5, 1, -6);
    CHECK(unsigned long long, add, ULLONG_MAX, -1, 0, ULLONG_MAX - 1);
    CHECK(long long, add, LLONG_MIN, ULLONG_MAX, 0, LLONG_MAX);
    CHECK(long long, mul, -1, ULLONG_MAX, 1, 1);
    CHECK(unsigned long long, mul, -1LL, -1, 0, 1);
    CHECK(unsigned long long, sub, 0, 1, 1, ULLONG_MAX);
    CHECK(int, sub, 3u, 5u, 0, -2);
    CHECK(long long, sub, 0, 1ULL << 63, 0, LLONG_MIN);
    CHECK(long long, sub, LLONG_MIN, 1, 1, LLONG_MAX);
    CHECK(unsigned, add, UINT_MAX, 1u, 1, 0);
    CHECK(long long, add, UINT_MAX, UINT_MAX, 0, 2LL * UINT_MAX);
    CHECK(unsigned long long, mul, ULLONG_MAX, ULLONG_MAX, 1, 1);
}

@test void narrow_results(void) {
    CHECK(signed char, add, 100, 28, 1, -128);
    CHECK(signed char, sub, -100, 28, 0, -128);
    CHECK(unsigned char, mul, 16, 16, 1, 0);
    CHECK(short, mul, 256, 128, 1, -32768);
    CHECK(unsigned short, add, 65535, 0, 0, 65535);
    CHECK(char, add, 100, 27, 0, 127);
    CHECK(int, add, INT_MAX, 1, 1, INT_MIN);
}

@test void narrow_bitint_results(void) {
    int bad = 0;
    for (int a = -64; a < 64; a++)
        for (int b = -64; b < 64; b++) {
            _BitInt(7) r;
            int exact = a * b;
            bad += __builtin_mul_overflow(a, b, &r) !=
                   (exact < -64 || exact > 63);
            bad += r != (_BitInt(7))exact;
            unsigned _BitInt(7) u;
            exact = a - b;
            bad += __builtin_sub_overflow(a, b, &u) !=
                   (exact < 0 || exact > 127);
            bad += u != (unsigned _BitInt(7))exact;
        }
    AssertEq(bad, 0);
    CHECK(unsigned _BitInt(40), mul, 1LL << 30, 1LL << 11, 1, 0);
    CHECK(unsigned _BitInt(40), mul, 1LL << 30, 1LL << 9, 0, 1LL << 39);
    CHECK(_BitInt(64), add, LLONG_MAX, 1, 1, LLONG_MIN);
}

@test void wide(void) {
    CHECK(i128, mul, (i128)5, (i128)10, 0, 50);
    CHECK(i128, add, I128_MAX, 1, 1, I128_MIN);
    CHECK(i128, sub, I128_MIN, 1, 1, I128_MAX);
    CHECK(i128, mul, I128_MIN, -1, 1, I128_MIN);
    CHECK(i128, mul, I128_MAX, 2, 1, -2);
    CHECK(u128, mul, I128_MAX, 2, 0, U128_MAX - 1);
    CHECK(u128, mul, U128_MAX, U128_MAX, 1, 1);
    CHECK(u128, mul, U128_MAX, -1, 1, 1);
    CHECK(i128, sub, 0, (u128)1 << 127, 0, I128_MIN);
    CHECK(i128, sub, 0, U128_MAX, 1, 1);
    CHECK(i128, add, U128_MAX, I128_MIN, 0, I128_MAX);
    CHECK(u128, add, I128_MIN, (u128)1 << 127, 0, 0);
    CHECK(u128, sub, 0, 1, 1, U128_MAX);
    CHECK(long long, add, (i128)7, 1, 0, 8);
    CHECK(int, mul, (i128)1 << 70, 1, 1, 0);
    CHECK(i128, mul, ULLONG_MAX, ULLONG_MAX, 1, (u128)ULLONG_MAX * ULLONG_MAX);
    CHECK(i128, mul, LLONG_MIN, ULLONG_MAX, 0, (i128)LLONG_MIN * ULLONG_MAX);
}

@test void wide_bitint(void) {
    _BitInt(100) top = (_BitInt(100))1 << 98;
    CHECK(_BitInt(100), add, top, top, 1, -top - top);
    CHECK(_BitInt(100), sub, -top, top, 0, -top - top);
    CHECK(_BitInt(65), add, ULLONG_MAX, 0, 0, ULLONG_MAX);
    CHECK(_BitInt(65), add, ULLONG_MAX, 1, 1, -(_BitInt(66))ULLONG_MAX - 1);
    CHECK(unsigned _BitInt(65), add, ULLONG_MAX, ULLONG_MAX, 0,
          (u128)ULLONG_MAX * 2);
    CHECK(unsigned _BitInt(65), sub, (_BitInt(100))-1, 0, 1,
          ((u128)1 << 65) - 1);
}

enum Big : unsigned long long { BIG = ULLONG_MAX };

@test void operand_types(void) {
    enum Big big = BIG;
    CHECK(long long, sub, big, 1, 1, -2);
    CHECK(i128, add, big, 1, 0, (i128)1 << 64);
    CHECK(int, add, (bool)1, 'a', 0, 98);
    struct {
        int                a : 3;
        unsigned long long b : 40;
    } f = {-4, (1ULL << 40) - 1};
    signed char c;
    AssertEq(__builtin_add_overflow(f.a, -125, &c), 1);
    AssertEq(c, 127);
    int r;
    AssertEq(__builtin_mul_overflow(f.b, 2, &r), 1);
    AssertEq(r, -2);
}

static unsigned as_unsigned(long long x) {
    return x;
}

static short as_short(int x) {
    return x;
}

// Operands that are expressions, wrapped to their own type first.
@test void operand_expressions(void) {
    volatile unsigned u = UINT_MAX, zero = 0, one = 1;
    volatile int      i = 0x1ff, wide = 0x18000, minus = -1;
    unsigned long long r;
    long long          s;
    AssertFalse(__builtin_add_overflow(u + 1u, 1u, &r));
    AssertTrue(r == 1);
    AssertFalse(__builtin_add_overflow(-one, 1u, &r));
    AssertTrue(r == 1ULL << 32);
    AssertFalse(__builtin_mul_overflow(~zero, 2u, &r));
    AssertTrue(r == 2ULL * UINT_MAX);
    AssertFalse(__builtin_add_overflow((unsigned)minus, u << 4, &r));
    AssertTrue(r == 0x1ffffffefULL);
    AssertFalse(__builtin_add_overflow(as_unsigned(-1), 0u, &r));
    AssertTrue(r == UINT_MAX);
    AssertFalse(__builtin_add_overflow((unsigned char)i, (short)wide, &s));
    AssertEq(s, 255 - 32768);
    AssertFalse(__builtin_add_overflow(as_short(0x18000), (signed char)i, &s));
    AssertEq(s, -32769);
}

static int calls;

static int next(void) {
    return ++calls;
}

static int list(int a, int b, int c, int d) {
    return a * 1000 + b * 100 + c * 10 + d;
}

@test void arguments(void) {
    i128 r[4] = {};
    _BitInt(7) s[4] = {};
    calls = 0;
    AssertEq(__builtin_mul_overflow((i128)next(), next(), &r[next()]), 0);
    AssertTrue(calls == 3 && r[3] == 2);
    AssertEq(__builtin_add_overflow(next(), next(), &s[next() - 4]), 0);
    AssertTrue(calls == 6 && s[2] == 9);
    AssertEq(__builtin_add_overflow(r[3], r[3], &r[3]), 0);
    AssertTrue(r[3] == 4);
    AssertEq(__builtin_sub_overflow(1, 2, s), 0);
    AssertTrue(s[0] == -1);

    // As an argument, and as its own operand.
    int          i, j;
    volatile int v;
    AssertEq(list(1, 2, __builtin_add_overflow(INT_MAX, 1, &i), 4), 1214);
    AssertEq(__builtin_add_overflow(5, __builtin_add_overflow(INT_MAX, 1, &j),
                                    &i),
             0);
    AssertEq(i, 6);
    AssertEq(__builtin_add_overflow(
                 (i128)5, __builtin_mul_overflow(I128_MAX, 2, &r[0]), &r[1]),
             0);
    AssertTrue(r[1] == 6 && r[0] == -2);
    AssertEq(__builtin_sub_overflow(1, 2, &v), 0);
    AssertEq(v, -1);
}

@test void checked_macros(void) {
    i128 w;
    int  i;
    AssertFalse(ckd_add(&w, LLONG_MAX, LLONG_MAX));
    AssertTrue(w == (i128)LLONG_MAX * 2);
    AssertTrue(ckd_mul(&w, I128_MAX, 3));
    AssertTrue(ckd_sub(&i, INT_MIN, 1u));
    AssertEq(i, INT_MAX);
}
