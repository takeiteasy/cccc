// The common type of a _BitInt and every other integer type, against the rules
// of C23 6.3.1.8. No type here is promoted.
#include <stdio.h>
#include <cccc/testing.h>

// X(type, width, signed, order among the types of one width; 0 for _BitInt)
#define TYPES(X, ...)                                                          \
    X(int, 32, 1, 1, __VA_ARGS__)                                              \
    X(unsigned, 32, 0, 1, __VA_ARGS__)                                         \
    X(long, 64, 1, 2, __VA_ARGS__)                                             \
    X(unsigned long, 64, 0, 2, __VA_ARGS__)                                    \
    X(long long, 64, 1, 3, __VA_ARGS__)                                        \
    X(unsigned long long, 64, 0, 3, __VA_ARGS__)                               \
    X(__int128, 128, 1, 4, __VA_ARGS__)                                        \
    X(unsigned __int128, 128, 0, 4, __VA_ARGS__)                               \
    X(_BitInt(8), 8, 1, 0, __VA_ARGS__)                                        \
    X(unsigned _BitInt(8), 8, 0, 0, __VA_ARGS__)                               \
    X(_BitInt(31), 31, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(31), 31, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(32), 32, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(32), 32, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(33), 33, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(33), 33, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(63), 63, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(63), 63, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(64), 64, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(64), 64, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(65), 65, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(65), 65, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(127), 127, 1, 0, __VA_ARGS__)                                    \
    X(unsigned _BitInt(127), 127, 0, 0, __VA_ARGS__)                           \
    X(_BitInt(128), 128, 1, 0, __VA_ARGS__)                                    \
    X(unsigned _BitInt(128), 128, 0, 0, __VA_ARGS__)

// A macro does not expand inside itself, so the inner list has its own name.
#define TYPES_2(X, ...)                                                        \
    X(int, 32, 1, 1, __VA_ARGS__)                                              \
    X(unsigned, 32, 0, 1, __VA_ARGS__)                                         \
    X(long, 64, 1, 2, __VA_ARGS__)                                             \
    X(unsigned long, 64, 0, 2, __VA_ARGS__)                                    \
    X(long long, 64, 1, 3, __VA_ARGS__)                                        \
    X(unsigned long long, 64, 0, 3, __VA_ARGS__)                               \
    X(__int128, 128, 1, 4, __VA_ARGS__)                                        \
    X(unsigned __int128, 128, 0, 4, __VA_ARGS__)                               \
    X(_BitInt(8), 8, 1, 0, __VA_ARGS__)                                        \
    X(unsigned _BitInt(8), 8, 0, 0, __VA_ARGS__)                               \
    X(_BitInt(31), 31, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(31), 31, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(32), 32, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(32), 32, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(33), 33, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(33), 33, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(63), 63, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(63), 63, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(64), 64, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(64), 64, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(65), 65, 1, 0, __VA_ARGS__)                                      \
    X(unsigned _BitInt(65), 65, 0, 0, __VA_ARGS__)                             \
    X(_BitInt(127), 127, 1, 0, __VA_ARGS__)                                    \
    X(unsigned _BitInt(127), 127, 0, 0, __VA_ARGS__)                           \
    X(_BitInt(128), 128, 1, 0, __VA_ARGS__)                                    \
    X(unsigned _BitInt(128), 128, 0, 0, __VA_ARGS__)

struct Kind {
    const char *name;
    int         width, sign, order;
};

// The value bits and sign bit of `like`, whose type is what is asked for.
#define WIDTH(like)                                                            \
    ({                                                                         \
        int w = 0;                                                             \
        while (w < 128 && (__typeof__(like))((unsigned __int128)1 << w))       \
            w++;                                                               \
        w;                                                                     \
    })

static void check(struct Kind a, struct Kind b, int width, int sign) {
    bool a_ranks = a.width != b.width ? a.width > b.width : a.order >= b.order;
    struct Kind hi = a_ranks ? a : b, lo = a_ranks ? b : a;
    // The higher rank wins, unless it is signed and as narrow as the other.
    int want = hi.sign && !lo.sign && hi.width == lo.width ? 0 : hi.sign;
    if (width != hi.width || sign != want)
        printf("# %s + %s: width %d, signed %d\n", a.name, b.name, width, sign);
    AssertEq(width, hi.width);
    AssertEq(sign, want);
}

#define PAIR(U, uw, us, uo, T, tw, ts, to)                                     \
    {                                                                          \
        T a = 1;                                                               \
        U b = 1;                                                               \
        check((struct Kind){#T, tw, ts, to}, (struct Kind){#U, uw, us, uo},    \
              WIDTH(a + b), (__typeof__(a + b))-1 < 0);                        \
    }
#define ROW(T, w, s, o, ...)                                                   \
    {TYPES_2(PAIR, T, w, s, o)}

@test void every_pair(void) {
    TYPES(ROW, )
}

// At equal widths the standard type outranks the _BitInt.
@test void equal_widths(void) {
    _BitInt(32)          b32 = 1;
    unsigned _BitInt(32) u32 = 1;
    _BitInt(64)          b64 = 1;
    unsigned _BitInt(64) u64 = 1;
#define IS(e, T) AssertTrue(_Generic(e, T: 1, default: 0))
    IS(b32 + 1, int);
    IS(1 + b32, int);
    IS(u32 + 1u, unsigned);
    IS(1u + u32, unsigned);
    IS(u32 + 1, unsigned);
    IS(b64 + 1l, long);
    IS(1l + b64, long);
    IS(b64 + 1ll, long long);
    IS(u64 + 1ul, unsigned long);
    IS(u64 + 1l, unsigned long);
    IS(b64 + 1, _BitInt(64));
    IS(b32 + b64, _BitInt(64));
}

@test void mixed_operands(void) {
    volatile _BitInt(65)          wide = -3;
    volatile unsigned _BitInt(63) u63  = 1;
    volatile unsigned long long   big  = 1ull << 63;
    AssertTrue(wide < big);
    AssertTrue(u63 - 2ll < 0);
    AssertTrue((1 ? wide : big) < 0);
    static const int folded = (_BitInt(65))-3 < (1ull << 63);
    AssertEq(folded, 1);
}
