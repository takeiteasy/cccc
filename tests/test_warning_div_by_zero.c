// CCCC_FLAGS: -Wno-unused
// CCCC_EXPECT_STDERR: 22 warnings generated
// Each line that divides warns, on by default. None of them runs.
#include <cccc/reflection.h>

int  take(char c) { return c; }
void nothing(int c) { c /= 0; }

int conditions(int c) {
    if (1 / 0)
        return 1;
    while (1 % 0)
        return 2;
    for (; c / 0;)
        c++;
    do {
        c++;
    } while (c < 1 / 0);
    switch (1 / 0) {
        case 1: return 3;
    }
    return (1 / 0) && c;
}

int conversions(int c) {
    char          x    = 1 / 0;
    unsigned char a[2] = {2 / 0};
    int           v[2] = {0};
    int          *p    = v + 1 / 0;
    x                  = 5 % 0;
    return take(1 / 0) + (c << (1 / 0)) + x + a[0] + *p;
}

int divisors(int c, int *p) {
    constexpr int zero = 0;
    c                  = c / (1 - 1);
    c                  = c % 0u;
    c                  = c / zero;
    c                  = c / (int)0.5;
    c                  = (p - &c) / 0;
    c                  = ({ int y = 2 / 0; y; });
    int n[1 / 0];
    return c;
}

[[cccc::comptime]] Node *quotient(Node *n) {
    return Quote("$1 / 0", n);
}

int expanded(int c) {
    return quotient(c);
}

int main(int argc, char **argv) {
    if (argc > 100)
        return argc / 0;
    return 42;
}
