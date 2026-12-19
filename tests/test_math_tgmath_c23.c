// The C23 type-generic macros of <tgmath.h>, and the functions behind them.
#include <stdint.h>
#include <string.h>
#include <tgmath.h>

#define IS(e, T) _Generic((e), T: 1, default: 0)
#define CHECK(c)                                                               \
    do {                                                                       \
        if (!(c))                                                              \
            return __LINE__ % 100;                                             \
    } while (0)

static uint32_t bits(float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

int main(void) {
    float       f = 1.5f;
    double      d = 2.5;
    long double l = 3.5L;

    CHECK(IS(roundeven(f), float) && IS(roundeven(d), double) &&
          IS(roundeven(l), long double));
    CHECK(roundeven(0.5) == 0 && roundeven(1.5) == 2 && roundeven(2.5) == 2 &&
          roundeven(-2.5) == -2 && roundeven(-0.7) == -1);
    CHECK(signbit(roundeven(-0.5)) && signbit(roundeven(-0.0)));
    CHECK(roundeven(4503599627370497.0) == 4503599627370497.0);
    CHECK(isnan(roundeven(NAN)) && isinf(roundeven(-INFINITY)));

    CHECK(IS(nextup(f), float) && IS(nextdown(d), double));
    CHECK(nextup(1.0f) == 1.00000011920928955078125f);
    CHECK(nextdown(1.0) == 0.99999999999999988897769753748);
    CHECK(nextup(0.0) == 0x1p-1074 && nextdown(0.0) == -0x1p-1074);
    CHECK(nextup(-0x1p-1074) == 0 && signbit(nextup(-0x1p-1074)));
    CHECK(nextup(INFINITY) == INFINITY && nextup(-INFINITY) == -0x1.fffffffffffffp+1023);
    CHECK(isnan(nextup(NAN)));

    CHECK(IS(llogb(f), long) && llogb(8.0) == 3);
    CHECK(IS(exp10(f), float) && exp10(2.0) == 100.0);
    CHECK(IS(fmaximum(f, d), double) && fmaximum(1.0, 2.0) == 2.0);
    CHECK(IS(exp2m1(f), float) && IS(log2p1(l), long double) && IS(rsqrt(d), double));
    CHECK(IS(logp1(f), float) && IS(exp10m1(d), double) && IS(log10p1(l), long double));
    CHECK(IS(powr(f, d), double) && powr(2.0, 3.0) == 8.0);
    CHECK(IS(pown(f, 3), float) && IS(rootn(l, 3), long double) && IS(compoundn(d, 2), double));
    CHECK(pown(2.0, 3) == 8.0 && rootn(27.0, 3) == 3.0 && compoundn(1.0, 3) == 8.0);
    CHECK(exp2m1(3.0) == 7.0 && rsqrt(4.0) == 0.5);
    CHECK(fminimum_num(NAN, 3.0) == 3.0 && fmaximum_mag(-5.0, 3.0) == -5.0);
    CHECK(IS(fromfp(d, FP_INT_TONEAREST, 8), intmax_t) &&
          fromfp(2.5, FP_INT_TONEAREST, 8) == 2);
    CHECK(IS(ufromfpx(d, FP_INT_UPWARD, 8), uintmax_t));

    // The result type is the narrow one, from float, double or long double.
    CHECK(IS(fadd(f, f), float) && IS(fadd(d, d), float) && IS(fadd(l, l), float));
    CHECK(IS(fsqrt(2), float) && IS(ffma(f, f, f), float));
    CHECK(IS(dadd(f, f), double) && IS(dsqrt(l), double) && IS(dfma(d, d, d), double));
    CHECK(fadd(3, 4) == 7 && fsub(3, 5) == -2 && fmul(3, 5) == 15 &&
          fdiv(1, 4) == 0.25f && fsqrt(16) == 4 && ffma(2, 3, 4) == 10);
    CHECK(dadd(1, 2) == 3 && dsub(1, 2) == -1 && dmul(3, 5) == 15 &&
          ddiv(1, 4) == 0.25 && dsqrt(16) == 4 && dfma(2, 3, 4) == 10);

    // Rounded once: the double sum or product is already a float halfway
    // point (1 + 2^-24 loses the 2^-60 below it), so rounding that again
    // goes the wrong way.
    double half = 1.0 + 0x1p-24, tiny = 0x1p-60;
    CHECK((float)(half + tiny) == 1.0f);
    CHECK(fadd(half, tiny) == 1.00000011920928955078125f);
    CHECK(fsub(half, -tiny) == 1.00000011920928955078125f);
    CHECK(ffma(half, 1.0, tiny) == 1.00000011920928955078125f);
    CHECK(fadd(half, -tiny) == 1.0f);
    CHECK(bits(fadd(-0x1.e5992dp+0, -0x1.0936e8b9e2e20p-312)) == 0xbff2cc97u);
    CHECK(bits(fsub(0x1.e723d7p+0, 0x1.04f94d81584d9p-69)) == 0x3ff391ebu);
    CHECK(fmul(0x1p-100, 0x1p-100) == 0 && fmul(0x1p100, 0x1p100) == INFINITY);
    CHECK(fdiv(1, 0) == INFINITY && isnan(fdiv(0, 0)) && isnan(fsqrt(-1)));
    return 42;
}
