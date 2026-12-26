#include <cccc/testing.h>

typedef struct {
    int    a;
    double b;
} Pair;

// Leaves non-zero bytes where the next call puts its arrays.
static void dirty(void) {
    volatile unsigned char b[4096];
    for (int i = 0; i < 4096; i++)
        b[i] = 0x5a;
}

static int any(const void *p, unsigned long size) {
    const unsigned char *b   = p;
    int                  bad = 0;
    for (unsigned long i = 0; i < size; i++)
        bad |= b[i];
    return bad;
}

static int one(int n) {
    int a[n] = {};
    return any(a, sizeof a);
}

static int two(int n) {
    int a[n][n + 1] = {};
    return any(a, sizeof a);
}

static int fixed_rows(int n) {
    int a[n][4] = {};
    return any(a, sizeof a);
}

static int pairs(int n) {
    Pair a[n] = {};
    return any(a, sizeof a);
}

static int doubles(int n) {
    double a[n] = {};
    return any(a, sizeof a);
}

static int atomics(int n) {
    _Atomic int a[n] = {};
    int         bad  = 0;
    for (int i = 0; i < n; i++)
        bad |= a[i];
    return bad;
}

static int from_typedef(int n) {
    typedef int Row[n];
    Row         a = {};
    return any(a, sizeof a);
}

static int const_elements(int n) {
    const int a[n] = {};
    return any(a, sizeof a);
}

static int partial(int n) {
    int a[n] = {7};
    return a[0] == 7 ? any(a + 1, sizeof a - sizeof a[0]) : 1;
}

static int each_pass(int n) {
    int bad = 0;
    for (int k = 0; k < 3; k++) {
        int a[n] = {};
        bad |= any(a, sizeof a);
        a[n - 1] = 9;
    }
    return bad;
}

static int seen;

static void look(int (*a)[3]) {
    seen = (*a)[0] + (*a)[1] + (*a)[2];
}

static void cleaned(int n) {
    __attribute__((cleanup(look))) int a[n] = {};
    a[1] = 5;
}

#pragma cccc suite begin "vla_clear"

[[cccc::test]] void clears_every_element(void) {
    dirty();
    AssertEq(one(5), 0);
    dirty();
    AssertEq(two(3), 0);
    dirty();
    AssertEq(fixed_rows(3), 0);
    dirty();
    AssertEq(pairs(3), 0);
    dirty();
    AssertEq(doubles(3), 0);
    dirty();
    AssertEq(atomics(3), 0);
    dirty();
    AssertEq(from_typedef(5), 0);
    dirty();
    AssertEq(const_elements(5), 0);
    dirty();
    AssertEq(partial(5), 0);
}

[[cccc::test]] void clears_on_every_pass(void) {
    dirty();
    AssertEq(each_pass(3), 0);
}

[[cccc::test]] void clears_before_cleanup(void) {
    dirty();
    cleaned(3);
    AssertEq(seen, 5);
}

#pragma cccc suite end
