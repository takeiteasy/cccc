#include <cccc/testing.h>
#include <stdatomic.h>

typedef struct {
    int a, b;
} Pair;

typedef struct {
    long a, b;
} Wide;

typedef _Atomic int Counter;

struct Holder {
    char           pad;
    int            plain;
    _Atomic int    ints[3];
    _Atomic int    one;
    _Atomic(int *) ptr;
};

static _Atomic int         ints[4];
static Counter             counters[4];
static _Atomic Pair        pairs[4];
static _Atomic Wide        wides[4];
static _Atomic int         grid[2][3];
static _Atomic(int *)      ptrs[4];
static _Atomic double      doubles[4];
static _Atomic _Bool       bools[4];
static volatile _Atomic int both[4];
static const _Atomic int   consts[2] = {4, 5};
static volatile int        plain_volatile[4];
static const volatile int  const_volatile[2] = {6, 7};
static struct Holder       holders[2];
static int                 plain[4];

static void atomic_elements(int i) {
    ints[i]     = 3;
    counters[i] = 4;
    both[i]     = 5;
    grid[i][i]  = 6;
    doubles[i]  = 1.5;
    bools[i]    = 8;
    AssertEq(ints[i] + counters[i] + both[i] + grid[i][i], 18);
    AssertEq(consts[i], 4 + i);
    Assert(doubles[i] == 1.5 && bools[i] == 1);
    ints[i] += 2;
    ints[i]++;
    AssertEq(ints[i], 6);
    1 [ints] = 9;
    AssertEq(*(ints + 1), 9);
}

static void atomic_structs(int i) {
    pairs[i] = (Pair){5, 6};
    Pair p   = pairs[i];
    AssertEq(p.a * 10 + p.b, 56);
    wides[i] = (Wide){7, 8};
    Wide w   = wides[i];
    AssertEq(w.a * 10 + w.b, 78);
}

static void through_pointers(int i) {
    int          v[2] = {1, 2};
    _Atomic int *p    = ints;
    p[i]              = 7;
    AssertEq(*(p + i), 7);
    ptrs[i] = v;
    ptrs[i]++;
    AssertEq(*ptrs[i], 2);
    struct Holder *h = holders;
    h->ints[i]       = 8;
    h[i].one         = 9;
    h[i].ptr         = &v[i];
    AssertEq(h->ints[i] + h[i].one + *h[i].ptr, 18 + i);
}

static void volatile_elements(int i) {
    plain_volatile[i] = 1;
    plain_volatile[i] = 2;
    plain_volatile[i] += 3;
    AssertEq(plain_volatile[i], 5);
    AssertEq(const_volatile[i], 6 + i);
}

static void atomic_builtins(int i) {
    atomic_store(&ints[i], 3);
    AssertEq(atomic_fetch_add(&ints[i], 2), 3);
    int want = 5;
    Assert(atomic_compare_exchange_strong(&ints[i], &want, 9));
    AssertEq(atomic_load(&ints[i]), 9);
    plain[i] = 1;
    AssertEq(__atomic_fetch_add(&plain[i], 2, __ATOMIC_SEQ_CST), 1);
    AssertEq(__atomic_exchange_n(&plain[i], 7, __ATOMIC_SEQ_CST), 3);
    holders[i].plain = 4;
    AssertEq(__atomic_fetch_add(&holders[i].plain, 1, __ATOMIC_SEQ_CST), 4);
    AssertEq(holders[i].plain + plain[i], 12);
}

#pragma cccc suite begin "qualified_elements"

[[cccc::test]] void atomic_elements_test(void) {
    atomic_elements(0);
    atomic_elements(1);
}

[[cccc::test]] void atomic_structs_test(void) {
    atomic_structs(0);
    atomic_structs(1);
}

[[cccc::test]] void through_pointers_test(void) {
    through_pointers(0);
    through_pointers(1);
}

[[cccc::test]] void volatile_elements_test(void) {
    volatile_elements(0);
    volatile_elements(1);
}

[[cccc::test]] void atomic_builtins_test(void) {
    atomic_builtins(0);
    atomic_builtins(1);
}

[[cccc::test]] void local_arrays(void) {
    int                n    = 2;
    _Atomic int        a[3] = {1, 2, 3};
    const volatile int v[3] = {4, 5, 6};
    _Atomic Pair       s[2] = {{1, 2}, {3, 4}};
    Pair               p    = s[n - 1];
    AssertEq(a[n] + v[n] + p.b, 13);
}

#pragma cccc suite end
