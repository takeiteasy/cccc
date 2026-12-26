// CCCC_FLAGS: -Werror=div-by-zero
// Code that cannot run, and divisors that are not a constant zero.
#include <limits.h>

struct Empty {};

enum { SKIPPED = 0 && 1 / 0, TAKEN = 1 || 1 / 0, CHOSEN = 1 ? 3 : 1 / 0 };
enum { REMAINDER = 7 % -1, QUOTIENT = -7 / -1 };
_Static_assert(SKIPPED == 0 && TAKEN == 1 && CHOSEN == 3);
_Static_assert(REMAINDER == 0 && QUOTIENT == 7);
_Static_assert(LLONG_MIN / -1 == LLONG_MIN && LLONG_MIN % -1 == 0);

long difference(struct Empty *a, struct Empty *b) { return a - b; }

int skipped(int c) {
    if (0)
        return 1 / 0;
    if (c > 5)
        return 1 ? 2 : c / 0;
    if (0 && c / 0)
        return 3;
    if (1 || c / 0)
        return sizeof(1 / 0);
    return 0;
    return c / 0;
}

int not_constant(int c) {
    const int zero = 0;
    return c == 7 ? c / zero : 0;
}

int not_an_integer(int c) { return c / 0.0 > 1; }

int suppressed(int c) {
    if (c == 8)
#pragma cccc diagnostic push
#pragma cccc diagnostic ignored "-Wdiv-by-zero"
        return c / 0;
#pragma cccc diagnostic pop
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdivision-by-zero"
    if (c == 9)
        return c / 0;
#pragma GCC diagnostic pop
    return 0;
}

int main(void) {
    return skipped(6) == 2 && skipped(1) == 4 && !not_constant(1) &&
                   not_an_integer(1) && !suppressed(1)
               ? 42
               : 1;
}
