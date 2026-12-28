// Exact fractions with C's operators.
//   cccc run examples/operators/fraction.c
#include <cccc/operators.h>
#include <stdio.h>

typedef struct {
    long num, den; // den > 0, in lowest terms
} Fraction;

static Fraction fraction(long num, long den) {
    long a = num < 0 ? -num : num, b = den;
    while (b) {
        long rest = a % b;
        a         = b;
        b         = rest;
    }
    return a ? (Fraction){num / a, den / a} : (Fraction){0, 1};
}

@operator("+")
Fraction fraction_add(Fraction a, Fraction b) {
    return fraction(a.num * b.den + b.num * a.den, a.den * b.den);
}

@operator("-")
Fraction fraction_negate(Fraction a) { return (Fraction){-a.num, a.den}; }

@operator("-")
Fraction fraction_sub(Fraction a, Fraction b) { return a + -b; }

@operator("*")
Fraction fraction_mul(Fraction a, Fraction b) {
    return fraction(a.num * b.num, a.den * b.den);
}

@operator("/")
Fraction fraction_div_int(Fraction a, long n) {
    return fraction(n < 0 ? -a.num : a.num, a.den * (n < 0 ? -n : n));
}

@operator("==")
bool fraction_eq(Fraction a, Fraction b) {
    return a.num == b.num && a.den == b.den;
}

// Gives <, <=, > and >= too.
@operator("<=>")
int fraction_compare(Fraction a, Fraction b) {
    return a.num * b.den <=> b.num * a.den;
}

int main(void) {
    Fraction half = {1, 2}, third = {1, 3};
    Fraction sum  = half + third * half; // 2/3
    printf("%ld/%ld\n", sum.num, sum.den);

    Fraction total = {0, 1};
    for (int i = 1; i <= 4; i++)
        total += (Fraction){1, 1} / i;
    printf("1 + 1/2 + 1/3 + 1/4 = %ld/%ld\n", total.num, total.den);

    if (sum > half && sum != third && total - total == (Fraction){0, 1})
        return 42;
    return 1;
}
