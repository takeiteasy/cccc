// Suite: the type a bit-field or a small integer has in arithmetic. A native
// build must keep every cast that changes it.

#include <cccc/testing.h>

#define KIND(e)                                                                \
    _Generic((e),                                                              \
        int: 1,                                                                \
        unsigned: 2,                                                           \
        long: 3,                                                               \
        unsigned long: 4,                                                      \
        long long: 5,                                                          \
        unsigned long long: 6,                                                 \
        default: 0)

enum { INT = 1, UINT, LONG, ULONG, LLONG, ULLONG };

#define CHECK_FORMS(T, W, kind)                                                \
    do {                                                                       \
        struct {                                                               \
            T f : W;                                                           \
        } s = {0};                                                             \
        AssertEq(KIND(+s.f), kind);                                            \
        AssertEq(KIND(+(s.f = 0)), kind);                                      \
        AssertEq(KIND((s.f += 1) << 1), kind);                                 \
        AssertEq(KIND(+s.f++), kind);                                          \
        AssertEq(KIND(+--s.f), kind);                                          \
        AssertEq(KIND(+(0, s.f)), kind);                                       \
        AssertEq(KIND(~(1 ? s.f : s.f)), kind);                                \
        AssertEq(KIND(+({ s.f; })), kind);                                     \
        AssertEq(KIND(+(T)s.f), KIND(+(T)0));                                  \
    } while (0)

[[cccc::test]]
void test_bitfield_forms(void) {
    CHECK_FORMS(int, 20, INT);
    CHECK_FORMS(unsigned, 20, INT);
    CHECK_FORMS(unsigned, 32, UINT);
    CHECK_FORMS(long, 20, INT);
    CHECK_FORMS(unsigned long, 31, INT);
    CHECK_FORMS(unsigned long, 32, UINT);
    CHECK_FORMS(long long, 32, INT);
    CHECK_FORMS(long long, 33, LLONG);
    CHECK_FORMS(unsigned long long, 40, ULLONG);
    CHECK_FORMS(_Bool, 1, INT);
}

struct S {
    long long          g : 20;
    unsigned           u : 20;
    unsigned long long w : 32;
    long long          x : 40;
};

[[cccc::test]]
void test_cast_of_a_bitfield(void) {
    struct S s = {3, 0, 1, 1};
    AssertEq((long long)s.g << 40, 3298534883328LL);
    AssertEq((long long)s.g * 1000000000, 3000000000LL);
    AssertEq((long long)(s.g = 3) << 40, 3298534883328LL);
    AssertEq((long long)s.g++ << 40, 3298534883328LL);
    AssertEq((long long)(0, s.g) << 40, 4398046511104LL);
    AssertEq(~(unsigned)s.u >> 4, 0x0fffffffu);
    AssertEq((unsigned long long)s.w << 40, 1099511627776ULL);
    AssertEq((long long)(s.x = 1) << 41, 2199023255552LL);
}

[[cccc::test]]
void test_bitfield_without_a_cast(void) {
    struct S s = {3, 0, 1, 1};
    AssertEq((int)sizeof((s.g = 3) << 1), 4);
    AssertEq((int)sizeof(s.g++ + 0), 4);
    AssertTrue(-1 < (s.u = 5));
    AssertTrue(-1 < s.u++);
}

static long long second(int a, long long b) {
    (void)a;
    return b;
}

[[cccc::test]]
void test_bitfield_arguments(void) {
    struct S s = {3, 0, 1, 1};
    int      n = 0;
    AssertEq(second(n++, (long long)s.g << 40), 3298534883328LL);
    AssertEq(second(s.g++, (long long)s.g++ << 40) != 0, 1);
    AssertEq((int)s.g, 5);
}

[[cccc::test]]
void test_cast_of_a_small_unsigned(void) {
    unsigned char  c = 0;
    unsigned short h = 0;
    unsigned char  one = 1;
    AssertEq(~(unsigned)c >> 4, 0x0fffffffu);
    AssertEq(~(unsigned)h >> 4, 0x0fffffffu);
    AssertTrue((unsigned)c - (unsigned)one > 0);
    AssertEq((long long)((unsigned)c - one), 4294967295LL);
}
