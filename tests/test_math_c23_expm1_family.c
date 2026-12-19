// C23 exp2m1, exp10m1, log2p1, log10p1, logp1, rsqrt, powr, pown, rootn and
// compoundn: values, special cases, and the float and long double variants.
#include <math.h>

#define LN2 0.693147180559945309417232121458176568
#define LN10 2.302585092994045684017991454684364208
#define SQRT2 1.41421356237309504880168872420969808

static int near(double a, double b) {
    return fabs(a - b) <= 1e-12 * fmax(1.0, fabs(b));
}

int main(void) {
    // exp2m1 / exp10m1
    if (exp2m1(0.0) != 0.0 || signbit(exp2m1(0.0)) || !signbit(exp2m1(-0.0)))
        return 1;
    if (exp2m1(1.0) != 1.0 || exp2m1(-1.0) != -0.5 || exp2m1(-INFINITY) != -1.0)
        return 2;
    if (!near(exp2m1(1e-10), 1e-10 * LN2) || !near(exp2m1(0.5), SQRT2 - 1.0))
        return 3;
    if (exp10m1(1.0) != 9.0 || exp10m1(0.0) != 0.0 || !isinf(exp10m1(INFINITY)))
        return 4;
    if (!near(exp10m1(1e-10), 1e-10 * LN10))
        return 5;
    if (exp2m1f(3.0f) != 7.0f || exp10m1f(2.0f) != 99.0f)
        return 6;
    if (!near((double)exp2m1l(2.0L), 3.0) || !near((double)exp10m1l(1.0L), 9.0))
        return 7;

    // log2p1 / log10p1 / logp1
    if (log2p1(1.0) != 1.0 || log2p1(7.0) != 3.0 || log2p1(0.0) != 0.0)
        return 8;
    if (log2p1(-1.0) != -INFINITY || !isnan(log2p1(-2.0)))
        return 9;
    if (!near(log2p1(1e-10), 1e-10 / LN2) || !near(log2p1(-0.5), -1.0))
        return 10;
    if (log10p1(9.0) != 1.0 || log10p1(99.0) != 2.0 || log10p1(-1.0) != -INFINITY)
        return 11;
    if (!near(log10p1(1e-10), 1e-10 / LN10) || !isnan(log10p1(-3.0)))
        return 12;
    if (logp1(1e-10) != log1p(1e-10) || logp1(0.0) != 0.0 || !isnan(logp1(-2.0)))
        return 13;
    if (log2p1f(3.0f) != 2.0f || log10p1f(9.0f) != 1.0f || logp1f(0.0f) != 0.0f)
        return 14;
    if (!near((double)log2p1l(1.0L), 1.0) || !near((double)logp1l(1.0L), LN2))
        return 15;

    // rsqrt
    if (rsqrt(4.0) != 0.5 || rsqrt(INFINITY) != 0.0 || !isnan(rsqrt(-1.0)))
        return 16;
    if (rsqrt(0.0) != INFINITY || rsqrt(-0.0) != -INFINITY)
        return 17;
    if (rsqrtf(16.0f) != 0.25f || !near((double)rsqrtl(0.25L), 2.0))
        return 18;

    // powr
    if (powr(2.0, 10.0) != 1024.0 || powr(4.0, 0.5) != 2.0 || powr(5.0, 0.0) != 1.0)
        return 19;
    if (!isnan(powr(-2.0, 2.0)) || !isnan(powr(0.0, 0.0)) ||
        !isnan(powr(INFINITY, 0.0)) || !isnan(powr(1.0, INFINITY)))
        return 20;
    if (powr(1.0, 5.0) != 1.0 || powr(0.0, 3.0) != 0.0 || powr(0.0, -3.0) != INFINITY)
        return 21;
    if (powr(INFINITY, 2.0) != INFINITY || powr(INFINITY, -2.0) != 0.0 ||
        powr(0.0, -INFINITY) != INFINITY || powr(2.0, -INFINITY) != 0.0 ||
        powr(0.5, -INFINITY) != INFINITY)
        return 22;
    if (!isnan(powr(NAN, 1.0)) || !isnan(powr(1.0, NAN)))
        return 23;
    if (powrf(9.0f, 0.5f) != 3.0f || !near((double)powrl(2.0L, 3.0L), 8.0))
        return 24;

    // pown
    if (pown(2.0, 10) != 1024.0 || pown(-2.0, 3) != -8.0 || pown(-2.0, 2) != 4.0)
        return 25;
    if (pown(2.0, -2) != 0.25 || pown(NAN, 0) != 1.0 || pown(0.0, 0) != 1.0)
        return 26;
    if (pown(-0.0, 3) != 0.0 || !signbit(pown(-0.0, 3)) || pown(0.0, -1) != INFINITY ||
        pown(-0.0, -1) != -INFINITY)
        return 27;
    if (pown(-INFINITY, 3) != -INFINITY || pown(-INFINITY, 2) != INFINITY ||
        pown(-1.0, 9223372036854775807LL) != -1.0 || pown(-1.0, -9223372036854775807LL - 1) != 1.0)
        return 28;
    if (pownf(3.0f, 3) != 27.0f || !near((double)pownl(2.0L, 8), 256.0))
        return 29;

    // rootn
    if (rootn(8.0, 3) != 2.0 || rootn(-8.0, 3) != -2.0 || rootn(9.0, 2) != 3.0)
        return 30;
    if (rootn(5.0, 1) != 5.0 || rootn(4.0, -1) != 0.25 || rootn(4.0, -2) != 0.5)
        return 31;
    if (!near(rootn(16.0, 4), 2.0) || !near(rootn(1e300, 100), 1e3) ||
        !near(rootn(2.0, 7), pow(2.0, 1.0 / 7.0)))
        return 32;
    if (!isnan(rootn(4.0, 0)) || !isnan(rootn(-4.0, 2)) || !isnan(rootn(-INFINITY, 2)))
        return 33;
    if (rootn(0.0, 3) != 0.0 || rootn(-0.0, 3) != 0.0 || !signbit(rootn(-0.0, 3)) ||
        rootn(0.0, -3) != INFINITY || rootn(-0.0, -3) != -INFINITY || rootn(-0.0, 2) != 0.0 ||
        signbit(rootn(-0.0, 2)))
        return 34;
    if (rootn(INFINITY, 3) != INFINITY || rootn(INFINITY, -3) != 0.0 ||
        rootn(-INFINITY, 3) != -INFINITY)
        return 35;
    if (rootnf(27.0f, 3) != 3.0f || !near((double)rootnl(81.0L, 4), 3.0))
        return 36;

    // compoundn
    if (compoundn(1.0, 10) != 1024.0 || compoundn(0.5, 2) != 2.25 || compoundn(3.0, 0) != 1.0)
        return 37;
    if (fabs(compoundn(1e-10, 1000000000) - exp(0.1)) > 1e-10 || compoundn(0.0, 100) != 1.0)
        return 38;
    if (!isnan(compoundn(-2.0, 3)) || !isnan(compoundn(-2.0, 0)))
        return 39;
    if (compoundn(-1.0, 3) != 0.0 || compoundn(-1.0, -3) != INFINITY)
        return 40;
    if (compoundn(INFINITY, 2) != INFINITY || compoundn(INFINITY, -2) != 0.0)
        return 41;
    if (compoundnf(1.0f, 4) != 16.0f || !near((double)compoundnl(1.0L, 5), 32.0))
        return 43;
    return 42;
}
