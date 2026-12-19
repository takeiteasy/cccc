// <tgmath.h>: the argument types pick the function, and the result type.

#pragma cccc comptime include <cccc/reflection.h>
#include <stdio.h>
#include <tgmath.h>

#define IS(T, e) _Static_assert(_Generic((e), T: 1, default: 0), #e)

static void types(float f, double d, long double l, int i, float _Complex fc,
                  double _Complex dc) {
    int q;
    IS(float, acos(f));
    IS(double, acos(i));
    IS(long double, acos(l));
    IS(float _Complex, acos(fc));
    IS(double _Complex, acos(dc));
    IS(float, asin(f));
    IS(double, asin(i));
    IS(long double, asin(l));
    IS(float _Complex, asin(fc));
    IS(double _Complex, asin(dc));
    IS(float, atan(f));
    IS(double, atan(i));
    IS(long double, atan(l));
    IS(float _Complex, atan(fc));
    IS(double _Complex, atan(dc));
    IS(float, acosh(f));
    IS(double, acosh(i));
    IS(long double, acosh(l));
    IS(float _Complex, acosh(fc));
    IS(double _Complex, acosh(dc));
    IS(float, asinh(f));
    IS(double, asinh(i));
    IS(long double, asinh(l));
    IS(float _Complex, asinh(fc));
    IS(double _Complex, asinh(dc));
    IS(float, atanh(f));
    IS(double, atanh(i));
    IS(long double, atanh(l));
    IS(float _Complex, atanh(fc));
    IS(double _Complex, atanh(dc));
    IS(float, cos(f));
    IS(double, cos(i));
    IS(long double, cos(l));
    IS(float _Complex, cos(fc));
    IS(double _Complex, cos(dc));
    IS(float, sin(f));
    IS(double, sin(i));
    IS(long double, sin(l));
    IS(float _Complex, sin(fc));
    IS(double _Complex, sin(dc));
    IS(float, tan(f));
    IS(double, tan(i));
    IS(long double, tan(l));
    IS(float _Complex, tan(fc));
    IS(double _Complex, tan(dc));
    IS(float, cosh(f));
    IS(double, cosh(i));
    IS(long double, cosh(l));
    IS(float _Complex, cosh(fc));
    IS(double _Complex, cosh(dc));
    IS(float, sinh(f));
    IS(double, sinh(i));
    IS(long double, sinh(l));
    IS(float _Complex, sinh(fc));
    IS(double _Complex, sinh(dc));
    IS(float, tanh(f));
    IS(double, tanh(i));
    IS(long double, tanh(l));
    IS(float _Complex, tanh(fc));
    IS(double _Complex, tanh(dc));
    IS(float, exp(f));
    IS(double, exp(i));
    IS(long double, exp(l));
    IS(float _Complex, exp(fc));
    IS(double _Complex, exp(dc));
    IS(float, log(f));
    IS(double, log(i));
    IS(long double, log(l));
    IS(float _Complex, log(fc));
    IS(double _Complex, log(dc));
    IS(float, sqrt(f));
    IS(double, sqrt(i));
    IS(long double, sqrt(l));
    IS(float _Complex, sqrt(fc));
    IS(double _Complex, sqrt(dc));
    IS(float, cbrt(f));
    IS(double, cbrt(i));
    IS(long double, cbrt(l));
    IS(float, ceil(f));
    IS(double, ceil(i));
    IS(long double, ceil(l));
    IS(float, erf(f));
    IS(double, erf(i));
    IS(long double, erf(l));
    IS(float, erfc(f));
    IS(double, erfc(i));
    IS(long double, erfc(l));
    IS(float, exp2(f));
    IS(double, exp2(i));
    IS(long double, exp2(l));
    IS(float, expm1(f));
    IS(double, expm1(i));
    IS(long double, expm1(l));
    IS(float, floor(f));
    IS(double, floor(i));
    IS(long double, floor(l));
    IS(float, lgamma(f));
    IS(double, lgamma(i));
    IS(long double, lgamma(l));
    IS(float, log10(f));
    IS(double, log10(i));
    IS(long double, log10(l));
    IS(float, log1p(f));
    IS(double, log1p(i));
    IS(long double, log1p(l));
    IS(float, log2(f));
    IS(double, log2(i));
    IS(long double, log2(l));
    IS(float, logb(f));
    IS(double, logb(i));
    IS(long double, logb(l));
    IS(float, nearbyint(f));
    IS(double, nearbyint(i));
    IS(long double, nearbyint(l));
    IS(float, rint(f));
    IS(double, rint(i));
    IS(long double, rint(l));
    IS(float, round(f));
    IS(double, round(i));
    IS(long double, round(l));
    IS(float, tgamma(f));
    IS(double, tgamma(i));
    IS(long double, tgamma(l));
    IS(float, trunc(f));
    IS(double, trunc(i));
    IS(long double, trunc(l));
    IS(float, atan2(f, f));
    IS(double, atan2(i, f));
    IS(double, atan2(f, d));
    IS(long double, atan2(l, i));
    IS(float, copysign(f, f));
    IS(double, copysign(i, f));
    IS(double, copysign(f, d));
    IS(long double, copysign(l, i));
    IS(float, fdim(f, f));
    IS(double, fdim(i, f));
    IS(double, fdim(f, d));
    IS(long double, fdim(l, i));
    IS(float, fmax(f, f));
    IS(double, fmax(i, f));
    IS(double, fmax(f, d));
    IS(long double, fmax(l, i));
    IS(float, fmin(f, f));
    IS(double, fmin(i, f));
    IS(double, fmin(f, d));
    IS(long double, fmin(l, i));
    IS(float, fmod(f, f));
    IS(double, fmod(i, f));
    IS(double, fmod(f, d));
    IS(long double, fmod(l, i));
    IS(float, hypot(f, f));
    IS(double, hypot(i, f));
    IS(double, hypot(f, d));
    IS(long double, hypot(l, i));
    IS(float, nextafter(f, f));
    IS(double, nextafter(i, f));
    IS(double, nextafter(f, d));
    IS(long double, nextafter(l, i));
    IS(float, remainder(f, f));
    IS(double, remainder(i, f));
    IS(double, remainder(f, d));
    IS(long double, remainder(l, i));
    IS(float, pow(f, f));
    IS(double, pow(i, f));
    IS(double, pow(f, d));
    IS(long double, pow(l, i));
    IS(float _Complex, pow(fc, f));
    IS(double _Complex, pow(fc, i));
    IS(float, fabs(f));
    IS(float, fabs(fc));
    IS(double, fabs(dc));
    IS(float, fma(f, f, f));
    IS(double, fma(f, f, i));
    IS(float, frexp(f, &q));
    IS(float, ldexp(f, i));
    IS(float, scalbn(f, i));
    IS(float, scalbln(f, i));
    IS(float, remquo(f, f, &q));
    IS(float, nexttoward(f, l));
    IS(int, ilogb(f));
    IS(long, lrint(f));
    IS(long, lround(d));
    IS(long long, llrint(l));
    IS(long long, llround(f));
    IS(float, creal(fc));
    IS(float, creal(f));
    IS(double, cimag(i));
    IS(float, carg(fc));
    IS(double, cabs(fc)); // <complex.h>'s, not type-generic
    IS(float, cabsf(fc));
    IS(float _Complex, conj(f));
    IS(double _Complex, cproj(dc));
    (void)q;
}

static float quarter_v = 0.25f;

[[cccc::comptime]] Node *quarter(void) { return Quote("quarter_v"); }
[[cccc::comptime]] Node *nine(void) { return MakeFloatLiteral(9.0); }
[[cccc::comptime]] Node *two(void) { return MakeIntLiteral(2); }

int main(void) {
    int fails = 0, q = 0;
#define CHECK(e)                                                               \
    do {                                                                       \
        if (!(e))                                                              \
            printf("line %d: %s\n", __LINE__, #e), fails++;                    \
    } while (0)
    float          f = 4.0f;
    double _Complex z = CMPLX(3.0, 4.0);
    CHECK(sqrt(f) == 2.0f);
    CHECK(cbrt(27.0f) == 3.0f);
    CHECK(fmax(f, 9) == 9.0);
    CHECK(fma(f, f, 1.0f) == 17.0f);
    CHECK(frexp(8.0f, &q) == 0.5f && q == 4);
    CHECK(remquo(7.0, 2.0, &q) == -1.0);
    CHECK(ilogb(f) == 2 && lrint(f) == 4 && llround(2.5f) == 3);
    CHECK(ldexp(f, 2) == 16.0f);
    CHECK(fabs(z) == 5.0 && creal(z) == 3.0 && cimag(z) == 4.0);
    CHECK(cimag(conj(z)) == -4.0);
    CHECK(creal(2.0f) == 2.0f && carg(1.0) == 0.0);

    CHECK(sqrt(quarter()) == 0.5f);
    // float for a float argument, double once an integer is involved.
    CHECK(sqrt(quarter() * 8) == sqrtf(2.0f));
    CHECK(sqrt(two()) == sqrt(2.0));
    CHECK(pow(two(), quarter()) == pow(2.0, 0.25));
    CHECK(pow(two(), 3.0f) == 8.0);
    CHECK(sqrt(nine()) + fabs(quarter()) == 3.25);
    CHECK(ilogb(nine()) == 3);
    CHECK(fmod(nine(), two()) == 1.0);
    float r = sqrt(sqrt(quarter() * 4));
    CHECK(r == 1.0f);

    return fails ? 1 : 42;
}
