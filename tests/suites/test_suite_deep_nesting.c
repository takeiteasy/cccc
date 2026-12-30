// Deep nesting does not run out of registers, and gives the right value.
#include <cccc/testing.h>

struct Bits {
    int       a : 20;
    long long b : 34;
};
struct __attribute__((packed)) Packed {
    char      c;
    long long wide : 50;
};

struct Pair {
    int a, b;
};
struct Wide {
    unsigned _BitInt(100) v : 90;
};

static struct Bits   s[24], t[24][16];
static struct Packed k[24];
static int           global = 3;
static struct Pair   pairs[24][8];
static double        reals[24][8];
static struct Wide   wide[24];

static double minus(double a, float b) { return a - b; }
static int    minus_int(int a, int b) { return a - b; }

static void clear(void) {
    for (int i = 0; i < 24; i++) {
        s[i] = (struct Bits){1, 2};
        k[i] = (struct Packed){0, 3};
    }
}

// Assignments of other kinds of values, with the next level in the index.
#define PAIR(n, e)   ((pairs[n][(e) & 7] = (struct Pair){n, 2}).a)
#define REAL(n, e)   ((int)(reals[n][(e) & 7] = (n) + 0.5))
#define WIDE(n, e)   ((int)(wide[n].v = (e) + 1))
#define BLOCK(n, e)  ((int)block(e, 0.5))

// NEST(F, x) is F(23, F(22, ... F(0, x))).
#define NEST_6(F, n, x)                                                        \
    F(n + 5, F(n + 4, F(n + 3, F(n + 2, F(n + 1, F(n, x))))))
#define NEST(F, x)                                                             \
    NEST_6(F, 18, NEST_6(F, 12, NEST_6(F, 6, NEST_6(F, 0, x))))

#define SET(n, e)         (s[n].b = (e))
#define ADD(n, e)         (s[n].b += (e))
#define ADD_BOTH(n, e)    (s[n].a = s[n].b + (e))
#define POST(n, e)        (s[n].b += s[n].a++ + (e))
#define INDEX(n, e)       (s[(e) & 15].b = (n) + 1)
#define INDEX_TWICE(n, e)                                                      \
    (t[n][(k[n].wide += p[(e) & 7]) & 15].b += i + p[i & 3])
#define DISCARD(n, e)     (real[n] = 1, (t[n][(e) & 7].a += 1, (n) + 1))
#define SET_PACKED(n, e)  (k[n].wide = (e))
#define ADD_PACKED(n, e)  (k[n].wide += (e))
#define FROM_LOCAL(n, e)  (i - (e))
#define LESS(n, e)        (i < (e))
#define SHIFT(n, e)       (i << ((e) & 3))
#define WITH_CALL(n, e)   (i - minus_int(e, i))
#define FLOAT_FIRST(n, e) (int)minus(e, real * 2)
#define FLOAT_VALUE(n, e) (real - (e))

@test void bit_field_assignments(void) {
    clear();
    AssertEq((int)NEST(SET, 7), 7);
    AssertEq((int)s[23].b, 7);
    clear();
    AssertEq((int)NEST(ADD, 1), 49);
    AssertEq((int)s[0].b, 3);
    clear();
    AssertEq(NEST(ADD_BOTH, 1), 49);
    clear();
    AssertEq((int)NEST(POST, 1), 73);
    AssertEq(s[23].a, 2);
}

@test void packed_bit_fields(void) {
    clear();
    AssertEq((int)NEST(SET_PACKED, 9), 9);
    clear();
    AssertEq((int)NEST(ADD_PACKED, 1), 73);
    AssertEq((int)k[0].wide, 4);
}

@test void inside_an_index(void) {
    clear();
    AssertEq((int)NEST(INDEX, 2), 24);
    AssertEq((int)s[2].b, 19);
    AssertEq((int)s[7].b, 24);
}

@test void inside_an_index_and_comma(void) {
    int    list[8] = {0, 1, 2, 3, 4, 5, 6, 7}, *p = list, i = 2;
    double real[24] = {0};
    clear();
    AssertEq((int)NEST(INDEX_TWICE, 0), 4);
    AssertEq((int)t[23][7].b, 4);
    AssertEq(NEST(DISCARD, 0), 24);
    AssertEq(t[23][7].a, 1);
    AssertTrue(real[0] + real[23] == 2);
}

@test void loop_variables(void) {
    int i = 3;
    for (int n = 0; n < 5; n++)
        i++;
    AssertEq(NEST(FROM_LOCAL, 1), 1);
    AssertEq(FROM_LOCAL(0, NEST(FROM_LOCAL, 1)), 7);
    AssertEq(NEST(LESS, 9), 0);
    AssertEq(NEST(SHIFT, 1), 8);
    AssertEq(NEST(WITH_CALL, 1), 1);
    i = i - NEST(FROM_LOCAL, 2);
    AssertEq(i, 6);
}

@test void other_assignments(void) {
    AssertEq(NEST(PAIR, 1), 23);
    AssertEq(pairs[23][22 & 7].b, 2);
    AssertEq(NEST(REAL, 1), 23);
    AssertTrue(reals[23][22 & 7] == 23.5);
    AssertEq(NEST(WIDE, 1), 25);
    AssertEq((int)wide[0].v, 2);
}

@test void block_calls(void) {
    int (^block)(int, double) = ^(int a, double b) { return a + (int)(b * 2); };
    AssertEq(NEST(BLOCK, 1), 25);
}

@test void calls_with_floats(void) {
    volatile double real = 1.5;
    AssertEq(NEST(FLOAT_FIRST, 100), 28);
    AssertTrue(NEST(FLOAT_VALUE, 1) == 1);
    AssertEq((int)(NEST(FLOAT_FIRST, 100) + global), 31);
}
