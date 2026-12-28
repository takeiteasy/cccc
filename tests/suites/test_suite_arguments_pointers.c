// Suite: keyed arguments and defaults of functions with checked and owned
// pointers.

#include <cccc/arguments.h>
#include <cccc/borrow.h>
#include <cccc/checked.h>
#include <cccc/testing.h>
#include <stdlib.h>

int sum(int *@array @count(n) p, int n @default(3), int extra @default(n * 2)) {
    int s = extra;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

int first(int *@single p, int k @default(*p)) {
    return *p * 100 + k;
}

int take(int *@owned p, int n @default(*p)) {
    free(p);
    return n;
}

[[cccc::test]]
void test_count_names_a_defaulted_parameter(void) {
    int a[3] = {10, 12, 20};
    AssertEq(sum(a), 48);
    AssertEq(sum(a, 2), 26);
    AssertEq(sum(.n = 1, .p = a), 12);
    AssertEq(sum(a, .extra = 0), 42);
}

[[cccc::test]]
void test_default_reads_through_a_pointer(void) {
    int x = 7;
    AssertEq(first(&x), 707);
    AssertEq(first(&x, .k = 1), 701);
}

[[cccc::test]]
void test_owned_argument_moves_into_the_call(void) {
    int *@owned p = malloc(sizeof(int));
    if (!p)
        return;
    *p = 42;
    AssertEq(take(p), 42);
}
