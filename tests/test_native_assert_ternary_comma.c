// A `?:` with comma expressions as operands works in a native build.
#include <stdio.h>
#include <stdlib.h>
#define CHECK(expr) ((expr) ? (void)0 : (puts("failed: " #expr), abort()))
static int checked_add(int a, int b) {
    CHECK(a >= 0);
    CHECK(b >= 0);
    int s = a + b;
    CHECK(s == a + b);
    return s;
}
int main(void) {
    int c = 0, e = 0;
    int r = (c = 1, c + 1) ? (c + 10) : (e = 99, e + 1);
    if (r != 11 || e != 0)
        return 1;
    return checked_add(20, 22) - 20 + 20;
}
