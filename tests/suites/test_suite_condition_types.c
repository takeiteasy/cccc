#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <complex.h>

enum Color { RED, GREEN };
static int one(void) { return 1; }

[[cccc::comptime]] Node *same(Node *n) { return n; }

#pragma cccc suite begin "condition types"

[[cccc::test(return = 42)]]
int addresses(void) {
    int arr[2] = {0}, *null = 0;
    if (!arr || !one || null || !&arr[1])
        return 1;
    return arr && one && !null ? 42 : 2;
}

[[cccc::test(return = 42)]]
int null_pointer_constant(void) {
    if (nullptr)
        return 1;
    return !nullptr ? 42 : 2;
}

[[cccc::test(return = 42)]]
int floating(void) {
    double d = 0.5;
    _Float16 half = 0;
    if (!d || half)
        return 1;
    return d && !half ? 42 : 2;
}

[[cccc::test(return = 42)]]
int complex_value(void) {
    _Complex double zero = 0, imaginary = CMPLX(0.0, 2.0);
    if (zero)
        return 1;
    return imaginary ? 42 : 2;
}

[[cccc::test(return = 42)]]
int struct_member(void) {
    struct { int x; } s = {3};
    while (!s.x)
        return 1;
    return s.x ? 42 : 2;
}

[[cccc::test(return = 42)]]
int switch_integers(void) {
    enum Color c = GREEN;
    _Bool b = 1;
    unsigned _BitInt(12) w = 7;
    char ch = 'x';
    int hits = 0;
    switch (c) { case GREEN: hits++; }
    switch (w) { case 7: hits++; }
    switch (ch) { case 'x': hits++; }
    switch ((int)b) { case 1: hits++; }
    return hits == 4 ? 42 : hits;
}

[[cccc::test(return = 42)]]
int built_condition(void) {
    int n = 3;
    if (!same(n))
        return 1;
    while (same(n))
        n--;
    return same(n) ? 2 : 42;
}

#pragma cccc suite end
