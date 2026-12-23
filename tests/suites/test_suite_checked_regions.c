// CCCC_FLAGS: --testing
// Suite: what a checked region accepts. Its refusals are in
// tests/smoke/checked_regions.sh.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <assert.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Unbounded, so nothing to check; outside a region.
static int  *g_unbounded @array @bounds(unknown);
static char *g_text @ntarray @bounds(unknown);

#pragma cccc checked begin

struct View {
    int n;
    int *data @array @count(n);
    int fixed _Checked[2];
};

static int g_table _Checked[2][3] = {{1, 2, 3}, {4, 5, 6}};

_Checked static int sum(int *p @array @count(n), int n) {
    int total = 0;
    for (int i = 0; i < n; i++)
        total += p[i];
    return total;
}

static int * @single none(void) { return 0; }

static void maybe_write(int *p @array @bounds(unknown)) _Checked {
    if (p)
        p[0] = 9;
}

static int variadic(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int total = 0;
    for (int i = 0; i < n; i++)
        total += va_arg(ap, int);
    va_end(ap);
    return total;
}

[[cccc::test]]
void test_checked_sources(void) {
    int a _Checked[4] = {1, 2, 3, 4};
    int one           = 1;
    int *whole @array @count(4) = a;
    int *addr @single           = &one;
    int *null @single           = NULL;
    int *nil @single            = nullptr;
    int *made @single           = malloc(sizeof(int));
    int *either @array @count(2) = one ? whole : a;
    int *walked @array @count(2) = a + 2;
    *made                        = *addr + either[1] + walked[0];
    AssertEq(*made, 6);
    AssertTrue(null == nil);
    AssertTrue(none() == 0);
    AssertEq(sum(whole, 4) + sum(g_table[1], 3), 25);
    free(made);
}

[[cccc::test]]
void test_bounds_casts(void) {
    int a _Checked[4] = {1, 2, 3, 4};
    int *assumed @array @count(4) =
        assume_byte_count(malloc(4 * sizeof(int)), 4 * sizeof(int));
    memcpy(assumed, a, sizeof a);
    int *proved @array @count(2) = dynamic_count(assumed, 2);
    _Unchecked {
        int *loose                  = (int *)a;
        int  plain[2]               = {0};
        int *again @array @count(4) = assume_count(loose, 4);
        AssertEq(again[3] + plain[0], 4);
    }
    AssertEq(proved[1] + assumed[3], 6);
    free((int *)malloc(4));
    free(assumed);
}

[[cccc::test]]
void test_header_macros_and_types(void) {
    jmp_buf env;
    FILE   *out @single = stdout;
    AssertTrue(out != 0);
    signal(SIGINT, SIG_DFL);
    assert(out);
    if (setjmp(env))
        AssertTrue(0);
    AssertEq(variadic(2, 40, 2), 42);
}

[[cccc::test]]
void test_unknown_bounds(void) {
    int  backing _Checked[4] = {0};
    char text _Nt_checked[4] = "ab";
    struct View v            = {2, backing, {0}};
    g_unbounded              = v.data;
    g_unbounded[3]           = 42;
    g_text                   = text;
    g_text[0]                = 'x';
    maybe_write(g_unbounded);
    AssertEq(backing[0] + backing[3], 51);
    AssertTrue(text[0] == 'x');
}

#pragma cccc checked end
