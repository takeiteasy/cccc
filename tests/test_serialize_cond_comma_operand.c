// The condition and the else-branch of a `?:` keep the parentheses around a
// comma expression in emitted C. Without them, `a ? b : (c, d)` always runs d.

#include <stdio.h>
#include <stdlib.h>
#define CHECK(expr) ((expr) ? (void)0 : (puts("failed: " #expr), abort()))

// else-branch is a comma expression via the CHECK() macro
static int checked_add(int a, int b) {
    CHECK(a >= 0);      // must not abort
    CHECK(b >= 0);      // must not abort
    int s = a + b;
    CHECK(s == a + b);  // must not abort
    return s;
}

// Comma expressions in the condition and the else-branch.
static int cond_and_else_commas(void) {
    int c = 0, e = 0;
    int r = (c = 1, c + 1) ? (c + 10) : (e = 99, e + 1);
    // condition (c=1, c+1) == 2 -> truthy -> then-branch -> 11; e untouched
    return (r == 11 && e == 0) ? 20 : 0;
}

int main(void) {
    int v  = checked_add(10, 12);    // 22
    v     += cond_and_else_commas(); // + 20 -> 42
    return v;
}
