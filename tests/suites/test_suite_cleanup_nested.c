// Suite: a cleanup function nested in the function that uses it gets its
// parent's variables.
#include <cccc/testing.h>
#include <stdio.h>

#define CLEAN(f) __attribute__((cleanup(f)))

typedef struct { long a, b, c; } Big;

static char trace[256];
static int  trace_len;

static void note(int n) {
    if (trace_len)
        trace[trace_len++] = ' ';
    trace_len += snprintf(trace + trace_len, sizeof trace - trace_len, "%d", n);
}

static void note_plain(int *p) { note(*p); }

#define EXPECT_TRACE(call, want) \
    do { trace_len = 0; trace[0] = 0; call; AssertStrEq(trace, want); } while (0)

static int plain(int n) {
    void w(int *p) { note(*p); } int a CLEAN(w) = n;
    return a + 1;
}
static int deep(int n) {
    int base = n * 10;
    void out(int *p) { note(*p + base); }
    int mid(int m) {
        int k = m + 1;
        void in(int *p) { note(*p + base + k); }
        int low(int q) { int a CLEAN(in) = q; int b CLEAN(out) = q + 1; if (q > 2) return a; { int c CLEAN(in) = 9; } return b; }
        int a CLEAN(out) = m; int b CLEAN(in) = m; return low(m) + low(m + 2);
    }
    int z CLEAN(out) = 0;
    return mid(n);
}
static void loops(int n) {
    int sum = 0;
    void add(int *p) { sum += *p; note(sum); }
    for (int i CLEAN(add) = 1; i < n; i++) { int k CLEAN(add) = i; if (i == 1) continue; if (i == 3) break; }
    void row(void *p) { note(*(int *)p + sum); }
    int v[n] CLEAN(row); v[0] = 5;
}
static void mixed_header(void) {
    int t = 10;
    void w(int *p) { note(*p + t); }
    for (int i CLEAN(w) = 0, j CLEAN(note_plain) = 2; i < j; i++) {}
}
static Big big(int n) {
    int t = n;
    void w(Big *p) { t += p->a; note(t); } Big b CLEAN(w) = {n, 2, 3};
    return b;
}
static __int128 wide(int n) {
    int t = n;
    void w(__int128 *p) { note((int)*p + t); *p = 0; } __int128 v CLEAN(w) = n;
    return v + 1;
}
static double dbl(double d) {
    double t = d;
    void w(double *p) { note((int)(*p + t)); } double v CLEAN(w) = d;
    return v * 2;
}
static int init(int c) {
    int t = 1;
    void w(int *p) { note(*p + t); } int x CLEAN(w) = ({ int y CLEAN(w) = 4; if (c) return 9; y + 1; });
    return x;
}
static int rec(int n) {
    int me = n;
    void w(int *p) { note(*p * 10 + me); } int a CLEAN(w) = n * 2;
    return n ? rec(n - 1) + a : 0;
}
static int mut(int n) {
    int t = 0;
    { void w(int *p) { t += *p; } int a CLEAN(w) = n; int b CLEAN(w) = 2; } return t;
}

#pragma cccc suite begin "cleanup_nested"

[[cccc::test]]
void test_parent_variables(void) {
    EXPECT_TRACE(AssertEq(plain(1), 2), "1");
    EXPECT_TRACE(AssertEq(mut(5), 7), "");
    EXPECT_TRACE(AssertEq(rec(3), 12), "0 21 42 63");
}

[[cccc::test]]
void test_deeper_functions(void) {
    EXPECT_TRACE(AssertEq(deep(1), 5), "21 12 13 14 15 13 11 10");
    EXPECT_TRACE(AssertEq(deep(3), 8), "34 37 36 39 37 33 30");
}

[[cccc::test]]
void test_loops_and_vla(void) {
    EXPECT_TRACE(loops(5), "1 3 6 9 14");
    EXPECT_TRACE(mixed_header(), "2 12");
}

[[cccc::test]]
void test_returned_values(void) {
    Big b;
    EXPECT_TRACE(b = big(4), "8");
    AssertEq(b.a * 10 + b.c, 43);
    EXPECT_TRACE(AssertEq((int)wide(6), 7), "12");
    EXPECT_TRACE(AssertEq((int)dbl(1.5), 3), "3");
}

[[cccc::test]]
void test_jump_out_of_initializer(void) {
    EXPECT_TRACE(AssertEq(init(0), 5), "5 6");
    EXPECT_TRACE(AssertEq(init(1), 9), "5");
}

[[cccc::test]]
void test_inside_a_block(void) {
    int s = 40;
    int r = ^{
        int t = 1;
        void w(int *p) { t += *p; }
        { int k CLEAN(w) = 2; }
        return t;
    }();
    AssertEq(s + r, 43);
}

#pragma cccc suite end
