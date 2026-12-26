// CCCC_FLAGS: --testing
// Exchange, compare-exchange and compound assignment on _Atomic objects that
// are not 1/2/4/8-byte integers or pointers.
#include <cccc/testing.h>
#include <complex.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include <threads.h>

typedef struct { int a, b; } I2;
typedef struct { long a, b; } L2;
typedef struct { long v[5]; } L5;
typedef union { int i; float f; } Num;

#define I_ _Complex_I

#pragma cccc suite begin "atomic objects"

// `a`, `b` and `c` are different values of T; IS compares two.
#define EXCHANGE(name, T, IS, a, b, c)                                         \
    [[cccc::test(return = 42)]]                                                \
    int name(void) {                                                           \
        _Atomic T obj;                                                         \
        atomic_init(&obj, a);                                                  \
        T old = atomic_exchange(&obj, b);                                      \
        if (!IS(old, a))                                                       \
            return 1;                                                          \
        T seen = c;                                                            \
        if (atomic_compare_exchange_strong(&obj, &seen, a) || !IS(seen, b))    \
            return 2;                                                          \
        while (!atomic_compare_exchange_weak(&obj, &seen, c)) {}               \
        T now = atomic_load(&obj);                                             \
        return IS(now, c) ? 42 : 3;                                            \
    }
#define EQ(x, y)  ((x) == (y))
#define AB(x, y)  ((x).a == (y).a && (x).b == (y).b)
#define V5(x, y)  (!memcmp((x).v, (y).v, sizeof(x)))
#define INT(x, y) ((x).i == (y).i)

EXCHANGE(floats, float, EQ, 1.5f, 2.5f, -3)
EXCHANGE(doubles, double, EQ, 1.5, 2.5, -3)
EXCHANGE(long_doubles, long double, EQ, 1.5L, 2.5L, -3)
EXCHANGE(half_floats, _Float16, EQ, 1.5f, 2.5f, -3)
EXCHANGE(float_complexes, _Complex float, EQ, 1 + 2 * I_, 3 - I_, 4)
EXCHANGE(double_complexes, _Complex double, EQ, 1 + 2 * I_, 3 - I_, 4)
EXCHANGE(int128s, __int128, EQ, (__int128)1 << 100, 2, -3)
EXCHANGE(wide_bitints, _BitInt(100), EQ, (_BitInt(100))1 << 90, 2, -3)
EXCHANGE(small_structs, I2, AB, ((I2){1, 2}), ((I2){3, 4}), ((I2){5, 6}))
EXCHANGE(pair_structs, L2, AB, ((L2){1, 2}), ((L2){3, 4}), ((L2){5, 6}))
EXCHANGE(large_structs, L5, V5, ((L5){{1, 2, 3, 4, 5}}), ((L5){{6}}), ((L5){{7, 8}}))
EXCHANGE(unions, Num, INT, ((Num){.i = 1}), ((Num){.i = 2}), ((Num){.f = 3}))

#define COMPOUND(name, T)                                                      \
    [[cccc::test(return = 42)]]                                                \
    int name(void) {                                                           \
        _Atomic T x = 1;                                                       \
        T a = (x += 2), b = x++, c = ++x, d = x--, e = --x;                    \
        if (a != 3 || b != 3 || c != 5 || d != 5 || e != 3)                    \
            return 1;                                                          \
        x *= 8;                                                                \
        x /= 2;                                                                \
        x -= 2;                                                                \
        return x == 10 ? 42 : 2;                                               \
    }
COMPOUND(compound_float, float)
COMPOUND(compound_double, double)
COMPOUND(compound_long_double, long double)
COMPOUND(compound_half_float, _Float16)
COMPOUND(compound_int128, __int128)
COMPOUND(compound_wide_bitint, _BitInt(100))

[[cccc::test(return = 42)]]
int compound_complex(void) {
    _Atomic _Complex double z = 1 + I_;
    _Complex double r = (z *= 2);
    z += 1;
    return r == 2 + 2 * I_ && z == 3 + 2 * I_ ? 42 : 1;
}

[[cccc::test(return = 42)]]
int fetch_floating(void) {
    _Atomic double d = 1.5;
    _Atomic float f = 8;
    if (atomic_fetch_add(&d, 1) != 1.5 || atomic_fetch_sub(&f, 0.5) != 8)
        return 1;
    return d == 2.5 && f == 7.5f ? 42 : 2;
}

// The comparison is of bytes, not of values.
[[cccc::test(return = 42)]]
int negative_zero_differs(void) {
    _Atomic double d = -0.0;
    double seen = 0.0;
    if (atomic_compare_exchange_strong(&d, &seen, 1) || !signbit(seen))
        return 1;
    return atomic_compare_exchange_strong(&d, &seen, 1) && d == 1 ? 42 : 2;
}

struct Holder { char tag; _Atomic double d[3]; _Atomic L2 l; };
static struct Holder holder;
static int calls;
static int next(void) { return calls++; }

[[cccc::test(return = 42)]]
int members_and_elements(void) {
    struct Holder *p = &holder;
    calls = 0;
    p->d[next()] += 1.5;
    ++p->d[next()];
    double old = atomic_exchange(&p->d[next()], atomic_exchange(&p->d[0], 4));
    L2 first = {7, 8};
    atomic_store(&p->l, first);
    L2 l = atomic_exchange(&holder.l, ((L2){1, 2}));
    return calls == 3 && old == 0 && holder.d[0] == 4 && holder.d[1] == 1 &&
           holder.d[2] == 1.5 && l.a == 7 && l.b == 8 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int address_before_value(void) {
    _Atomic double d[2] = {10, 20};
    calls = 0;
    double old = atomic_exchange(&d[next()], next());
    return old == 10 && d[0] == 1 && calls == 2 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int literal_operands(void) {
    _Atomic I2 s;
    atomic_init(&s, ((I2){1, 2}));
    bool ok = atomic_compare_exchange_strong(&s, (&(I2){1, 2}), ((I2){3, 4}));
    I2 now = s;
    return ok && now.a == 3 && now.b == 4 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int generic_builtins(void) {
    int a = 1, b = 2, c = 0;
    __atomic_exchange(&a, &b, &c, __ATOMIC_ACQ_REL);
    double d = 1, e = 2, f = 0;
    __atomic_store(&d, &e, __ATOMIC_RELEASE);
    __atomic_load(&d, &f, __ATOMIC_ACQUIRE);
    int one[1] = {9}, got;
    __atomic_exchange(one, &a, &got, __ATOMIC_SEQ_CST);
    _Alignas(16) L2 s = {1, 2};
    L2 seen = {1, 2}, want = {3, 4}, r;
    if (!__atomic_compare_exchange(&s, &seen, &want, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
        return 1;
    if (__atomic_compare_exchange(&s, &seen, &want, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
        return 2;
    __atomic_load(&s, &r, __ATOMIC_SEQ_CST);
    return a == 2 && c == 1 && f == 2 && got == 9 && one[0] == 2 &&
           seen.b == 4 && r.a == 3 && __has_builtin(__atomic_exchange) ? 42 : 3;
}

static _Atomic double total;
static _Atomic L2 balance;

static int add(void *arg) {
    (void)arg;
    for (int i = 0; i < 1000; i++) {
        total += 1;
        L2 old = balance, new;
        do {
            new = old;
            new.a++;
            new.b--;
        } while (!atomic_compare_exchange_weak(&balance, &old, new));
        if (i % 50 == 0)
            thrd_yield();
    }
    return 0;
}

static int run_threads(void) {
    thrd_t t[4];
    for (int i = 0; i < 4; i++)
        thrd_create(&t[i], add, NULL);
    for (int i = 0; i < 4; i++)
        thrd_join(t[i], NULL);
    L2 b = balance;
    return total == 4000 && b.a == 4000 && b.b == -4000 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int threads_agree(void) { return run_threads(); }

[[cccc::test(return = 42, reject_stderr = "DETECTED", flags = "-3 -fthread-safety")]]
int threads_agree_checked(void) { return run_threads(); }

[[cccc::test(return = 42)]]
int complex_operands(void) {
    _Complex double k = 1 + 2 * I_, v = 5 + 6 * I_;
    _Atomic _Complex double z = 3 + 4 * I_;
    if (k + atomic_exchange(&z, v) != 4 + 6 * I_)
        return 1;
    return atomic_exchange(&z, k) * k == v * k ? 42 : 2;
}

#pragma cccc suite end
