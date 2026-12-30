// Suite: _Atomic members that packing puts at every offset within 16 bytes.
#include <cccc/testing.h>
#include <stdatomic.h>

typedef struct { short a, b, c, d; } Four;

#define PACKED __attribute__((packed))

// Runs plain and named accesses on a member of type T, `n` bytes in.
#define ACCESSES(T, n)                                                         \
    do {                                                                       \
        struct PACKED { char pad[n]; _Atomic(T) v; _Atomic(T) more[2]; }       \
            s __attribute__((aligned(16))) = {.v = 1}, *p = &s;                \
        AssertTrue(s.v == 1);                                                  \
        s.v = 2;                                                               \
        s.v += 3;                                                              \
        AssertTrue(s.v++ == 5 && --p->v == 5);                                 \
        T old = p->v, new = 9;                                                 \
        AssertTrue(atomic_compare_exchange_strong(&p->v, &old, new));          \
        AssertTrue(!atomic_compare_exchange_strong(&p->v, &old, new));         \
        AssertTrue(old == 9 && atomic_exchange(&s.v, 7) == 9);                 \
        atomic_store_explicit(&s.v, 8, memory_order_release);                  \
        AssertTrue(atomic_load_explicit(&s.v, memory_order_acquire) == 8);     \
        AssertTrue(atomic_fetch_add(&s.v, 4) == 8);                            \
        int i = n & 1;                                                         \
        p->more[i] = p->more[!i] = s.v;                                        \
        AssertTrue(p->more[0] + p->more[1] == 24 && s.v == 12);                \
    } while (0)

#define EVERY_OFFSET(T)                                                        \
    ACCESSES(T, 1); ACCESSES(T, 2); ACCESSES(T, 3); ACCESSES(T, 4);            \
    ACCESSES(T, 5); ACCESSES(T, 6); ACCESSES(T, 7); ACCESSES(T, 8);            \
    ACCESSES(T, 9); ACCESSES(T, 10); ACCESSES(T, 11); ACCESSES(T, 12);         \
    ACCESSES(T, 13); ACCESSES(T, 14); ACCESSES(T, 15)

#pragma cccc suite begin "atomic_misaligned"

[[cccc::test]]
void test_char_and_short(void) { EVERY_OFFSET(unsigned char); EVERY_OFFSET(short); }
[[cccc::test]]
void test_int(void) { EVERY_OFFSET(int); }
[[cccc::test]]
void test_long(void) { EVERY_OFFSET(unsigned long); }
[[cccc::test]]
void test_floating(void) { EVERY_OFFSET(float); EVERY_OFFSET(double); }
[[cccc::test]]
void test_sixteen_bytes(void) { EVERY_OFFSET(__int128); }

#pragma pack(push, 2)
typedef struct { short pad; volatile _Atomic long v; _Atomic(int *) p; _Atomic _Bool b; } Pragma;
#pragma pack(pop)

[[cccc::test]]
void test_pragma_pack(void) {
    static int ints[3] = {1, 2, 3};
    Pragma     s __attribute__((aligned(16))) = {.v = 40, .p = ints};
    s.v += 2;
    s.p++;
    s.b = s.v;
    AssertEq(s.v, 42);
    AssertEq(*s.p, 2);
    AssertEq(s.b, 1);
}

struct PACKED Outer { char pad[13]; struct PACKED { char c; _Atomic(Four) f; _Atomic int n; } in; };

[[cccc::test]]
void test_nested_and_struct_values(void) {
    struct Outer o __attribute__((aligned(16))) = {.in.n = 5}, *p = &o;
    Four         f = {1, 2, 3, 4};
    p->in.f = f;
    f       = o.in.f;
    AssertEq(f.a * 1000 + f.b * 100 + f.c * 10 + f.d, 1234);
    int calls = 0, order = 0;
    (order = order * 10 + 2, p)->in.n = (order = order * 10 + 1, ++calls + o.in.n);
    AssertEq(o.in.n, 6);
    AssertEq(calls, 1);
    AssertEq(order, 12);
    int (^b)(void) = ^int { return p->in.n; };
    AssertEq(b() + ({ int k = o.in.n; k; }) + (o.in.n ? o.in.n : 0), 18);
}

#pragma cccc suite end
