// Suite: the value of an assignment, ++ or -- on a bit-field.
// CCCC_SAFETY_OFF: overflow -- steps a 64-bit field past its limits

#include <cccc/testing.h>
#include <stdlib.h>

// The expected values come from shifts on a full-width integer.
#define CUT(T, W, v)                                                           \
    ((T)((T)-1 < 0 ? (long long)((unsigned long long)(v) << (64 - (W))) >>     \
                         (64 - (W))                                            \
                   : (long long)((unsigned long long)(v) << (64 - (W)) >>      \
                                 (64 - (W)))))

#define CHECK_FIELD(T, W)                                                      \
    do {                                                                       \
        struct {                                                               \
            T before : 1;                                                      \
            T f : W;                                                           \
            T after : 5;                                                       \
        } s = {0};                                                             \
        unsigned long long top = ~0ull >> (64 - (W));                          \
        T v[] = {CUT(T, W, 0), CUT(T, W, top), CUT(T, W, top >> 1),            \
                 CUT(T, W, (top >> 1) + 1)};                                   \
        for (int i = 0; i < 4; i++) {                                          \
            unsigned long long u = (unsigned long long)v[i];                   \
            AssertEq((T)(s.f = v[i]), v[i]);                                   \
            AssertEq((T)s.f++, v[i]);                                          \
            AssertEq((T)s.f, CUT(T, W, u + 1));                                \
            AssertEq((T)s.f--, CUT(T, W, u + 1));                              \
            AssertEq((T)s.f, v[i]);                                            \
            AssertEq((T)s.f--, v[i]);                                          \
            AssertEq((T)++s.f, v[i]);                                          \
            AssertEq((T)--s.f, CUT(T, W, u - 1));                              \
            AssertEq((T)(s.f ^= 1), CUT(T, W, (u - 1) ^ 1));                   \
        }                                                                      \
        AssertEq((int)s.before, 0);                                            \
        AssertEq((int)s.after, 0);                                             \
    } while (0)

#define CHECK_NARROW(T)                                                        \
    CHECK_FIELD(T, 1);                                                         \
    CHECK_FIELD(T, 3);                                                         \
    CHECK_FIELD(T, 20);                                                        \
    CHECK_FIELD(T, 31)

#define CHECK_WIDE(T)                                                          \
    CHECK_NARROW(T);                                                           \
    CHECK_FIELD(T, 32);                                                        \
    CHECK_FIELD(T, 33);                                                        \
    CHECK_FIELD(T, 40);                                                        \
    CHECK_FIELD(T, 63);                                                        \
    CHECK_FIELD(T, 64)

[[cccc::test]]
void test_int_fields(void) {
    CHECK_NARROW(int);
    CHECK_NARROW(unsigned);
}

[[cccc::test]]
void test_long_fields(void) {
    CHECK_WIDE(long);
    CHECK_WIDE(unsigned long);
    CHECK_WIDE(long long);
    CHECK_WIDE(unsigned long long);
}

[[cccc::test]]
void test_assignment_yields_the_field(void) {
    struct {
        int      a : 3;
        unsigned b : 3;
        int      c : 3;
    } s = {0};
    int v = (s.a = 5);
    AssertEq(v, -3);
    AssertEq((s.a += 6), 3);
    AssertEq((s.b = 9), 1);
    int w = s.c = s.b = 15;
    AssertEq(w, -1);
}

[[cccc::test]]
void test_bool_field(void) {
    struct {
        _Bool b : 1;
    } s = {1};
    AssertEq((int)s.b++, 1);
    AssertEq((int)s.b--, 1);
    AssertEq((int)s.b--, 0);
    AssertEq((int)s.b, 1);
    s.b = 0;
    AssertEq((int)s.b++, 0);
}

[[cccc::test]]
void test_bitint_fields(void) {
    struct {
        _BitInt(20) n : 5;
        unsigned _BitInt(20) u : 5;
        _BitInt(100) w : 70;
        unsigned _BitInt(100) x : 70;
    } s = {0};
    _BitInt(100) top = ((_BitInt(100))1 << 69) - 1;
    unsigned _BitInt(100) all = ((unsigned _BitInt(100))1 << 70) - 1;
    s.n = 15;
    AssertTrue(s.n++ == 15 && s.n == -16 && --s.n == 15);
    AssertTrue(s.u-- == 0 && s.u == 31 && ++s.u == 0);
    s.w = top;
    AssertTrue(s.w++ == top && s.w == -top - 1);
    AssertTrue(--s.w == top && (s.w += 1) == -top - 1);
    AssertTrue(s.x-- == 0 && s.x == all && ++s.x == 0);
}

struct Pair {
    unsigned a : 3;
    int      b : 20;
};

static int          calls;
static struct Pair *counted(struct Pair *p) {
    calls++;
    return p;
}

[[cccc::test]]
void test_object_is_evaluated_once(void) {
    struct Pair *p = calloc(2, sizeof *p);
    int          i = 0;
    AssertEq((int)counted(p)->a++, 0);
    AssertEq((int)p[i++].a--, 1);
    AssertEq((int)++counted(p)->b, 1);
    p[i].a++, p[i].b--;
    AssertEq(i, 1);
    AssertEq(calls, 2);
    AssertEq((int)p[1].a, 1);
    AssertEq((int)p[1].b, -1);
    volatile struct Pair v = {7, 5};
    AssertEq((int)v.a++, 7);
    AssertEq((int)v.a, 0);
    free(p);
}

[[cccc::test]]
void test_values_as_operands_of_sizeof(void) {
    struct Pair p = {1, 2};
    AssertEq((int)sizeof(p.a + 0), 4);
    AssertEq((int)sizeof(+p.b), 4);
    typeof(p.b + 0) sum = p.a + p.b;
    AssertEq(sum, 3);
    AssertEq(_Generic(p.a, unsigned: 1, default: 2), 1);
}

[[cccc::test]]
void test_library_macros_take_bitfields(void) {
    struct Pair p = {1, 2};
    AssertTrue(p.a);
    AssertEq(p.a, 1);
    AssertNeq(p.a, p.b);
    AssertLt(p.a, p.b);
    AssertGe(p.b, p.a);
}
