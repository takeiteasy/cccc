// A _Complex value assigned through an address that calls a function.
#include <complex.h>

static double _Complex v;
static float _Complex  fv;
static double _Complex a[3];
static int             n;

static double noise(double x, double y, double z) { return x * y * z; }
static double _Complex *at(void) { noise(3, 4, 5); return &v; }
static float _Complex *float_at(void) { noise(3, 4, 5); return &fv; }
static int next(void) { noise(5, 5, 5); return n++; }
static double _Complex plus_one(double _Complex z) { noise(9, 9, 9); return z + 1; }

int main(void) {
    double _Complex z = 1 + 2 * I;
    *at() = z * 2;
    if (v != 2 + 4 * I)
        return 1;
    *float_at() = z;
    if (fv != 1 + 2 * I)
        return 2;
    a[next()] = a[next()] = z;
    if (a[0] != z || a[1] != z || n != 2)
        return 3;
    if ((*at() = z) * 2 != 2 + 4 * I)
        return 4;
    *at() += z;
    if (v != 2 + 4 * I)
        return 5;
    a[next()] = z + plus_one(*at());
    if (a[2] != 4 + 6 * I)
        return 6;
    return 42;
}
