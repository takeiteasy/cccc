/* tgmath.h - type-generic math macros for CCCC */

#ifndef __TGMATH_H
#define __TGMATH_H

#include "math.h"
#include "complex.h"

#define __cccc_tg(fn, ...) __builtin_tgmath(fn##f, fn, fn##l, __VA_ARGS__)
#define __cccc_tg_complex(fn, ...)                                             \
    __builtin_tgmath(fn##f, fn, fn##l, c##fn##f, c##fn, c##fn##l, __VA_ARGS__)

#define acos(x) __cccc_tg_complex(acos, (x))
#define asin(x) __cccc_tg_complex(asin, (x))
#define atan(x) __cccc_tg_complex(atan, (x))
#define acosh(x) __cccc_tg_complex(acosh, (x))
#define asinh(x) __cccc_tg_complex(asinh, (x))
#define atanh(x) __cccc_tg_complex(atanh, (x))
#define cos(x) __cccc_tg_complex(cos, (x))
#define sin(x) __cccc_tg_complex(sin, (x))
#define tan(x) __cccc_tg_complex(tan, (x))
#define cosh(x) __cccc_tg_complex(cosh, (x))
#define sinh(x) __cccc_tg_complex(sinh, (x))
#define tanh(x) __cccc_tg_complex(tanh, (x))
#define exp(x) __cccc_tg_complex(exp, (x))
#define log(x) __cccc_tg_complex(log, (x))
#define sqrt(x) __cccc_tg_complex(sqrt, (x))
#define pow(x, y) __cccc_tg_complex(pow, (x), (y))
#define fabs(x)                                                                \
    __builtin_tgmath(fabsf, fabs, fabsl, cabsf, cabs, cabsl, (x))

#define atan2(x, y) __cccc_tg(atan2, (x), (y))
#define cbrt(x) __cccc_tg(cbrt, (x))
#define ceil(x) __cccc_tg(ceil, (x))
#define copysign(x, y) __cccc_tg(copysign, (x), (y))
#define erf(x) __cccc_tg(erf, (x))
#define erfc(x) __cccc_tg(erfc, (x))
#define exp2(x) __cccc_tg(exp2, (x))
#define expm1(x) __cccc_tg(expm1, (x))
#define fdim(x, y) __cccc_tg(fdim, (x), (y))
#define floor(x) __cccc_tg(floor, (x))
#define fma(x, y, z) __cccc_tg(fma, (x), (y), (z))
#define fmax(x, y) __cccc_tg(fmax, (x), (y))
#define fmin(x, y) __cccc_tg(fmin, (x), (y))
#define fmod(x, y) __cccc_tg(fmod, (x), (y))
#define frexp(x, y) __cccc_tg(frexp, (x), (y))
#define hypot(x, y) __cccc_tg(hypot, (x), (y))
#define ilogb(x) __cccc_tg(ilogb, (x))
#define ldexp(x, y) __cccc_tg(ldexp, (x), (y))
#define lgamma(x) __cccc_tg(lgamma, (x))
#define llrint(x) __cccc_tg(llrint, (x))
#define llround(x) __cccc_tg(llround, (x))
#define log10(x) __cccc_tg(log10, (x))
#define log1p(x) __cccc_tg(log1p, (x))
#define log2(x) __cccc_tg(log2, (x))
#define logb(x) __cccc_tg(logb, (x))
#define lrint(x) __cccc_tg(lrint, (x))
#define lround(x) __cccc_tg(lround, (x))
#define nearbyint(x) __cccc_tg(nearbyint, (x))
#define nextafter(x, y) __cccc_tg(nextafter, (x), (y))
#define nexttoward(x, y) __cccc_tg(nexttoward, (x), (y))
#define remainder(x, y) __cccc_tg(remainder, (x), (y))
#define remquo(x, y, z) __cccc_tg(remquo, (x), (y), (z))
#define rint(x) __cccc_tg(rint, (x))
#define round(x) __cccc_tg(round, (x))
#define scalbn(x, y) __cccc_tg(scalbn, (x), (y))
#define scalbln(x, y) __cccc_tg(scalbln, (x), (y))
#define tgamma(x) __cccc_tg(tgamma, (x))
#define trunc(x) __cccc_tg(trunc, (x))

/* C23 */
#define roundeven(x) __cccc_tg(roundeven, (x))
#define llogb(x) __cccc_tg(llogb, (x))
#define nextup(x) __cccc_tg(nextup, (x))
#define nextdown(x) __cccc_tg(nextdown, (x))
#define exp10(x) __cccc_tg(exp10, (x))
#define sinpi(x) __cccc_tg(sinpi, (x))
#define cospi(x) __cccc_tg(cospi, (x))
#define tanpi(x) __cccc_tg(tanpi, (x))
#define asinpi(x) __cccc_tg(asinpi, (x))
#define acospi(x) __cccc_tg(acospi, (x))
#define atanpi(x) __cccc_tg(atanpi, (x))
#define atan2pi(x, y) __cccc_tg(atan2pi, (x), (y))
#define fmaximum(x, y) __cccc_tg(fmaximum, (x), (y))
#define fminimum(x, y) __cccc_tg(fminimum, (x), (y))
#define fmaximum_mag(x, y) __cccc_tg(fmaximum_mag, (x), (y))
#define fminimum_mag(x, y) __cccc_tg(fminimum_mag, (x), (y))
#define fmaximum_num(x, y) __cccc_tg(fmaximum_num, (x), (y))
#define fminimum_num(x, y) __cccc_tg(fminimum_num, (x), (y))
#define fmaximum_mag_num(x, y) __cccc_tg(fmaximum_mag_num, (x), (y))
#define fminimum_mag_num(x, y) __cccc_tg(fminimum_mag_num, (x), (y))
#define fromfp(x, r, w) __cccc_tg(fromfp, (x), (r), (w))
#define ufromfp(x, r, w) __cccc_tg(ufromfp, (x), (r), (w))
#define fromfpx(x, r, w) __cccc_tg(fromfpx, (x), (r), (w))
#define ufromfpx(x, r, w) __cccc_tg(ufromfpx, (x), (r), (w))

/* The narrowing functions: float from the double function, or from the long
 * double one for a long double argument. */
#define __cccc_tg_narrow_f(fn, ...) __builtin_tgmath(fn, fn##l, __VA_ARGS__)
#define fadd(x, y) __cccc_tg_narrow_f(fadd, (x), (y))
#define fsub(x, y) __cccc_tg_narrow_f(fsub, (x), (y))
#define fmul(x, y) __cccc_tg_narrow_f(fmul, (x), (y))
#define fdiv(x, y) __cccc_tg_narrow_f(fdiv, (x), (y))
#define ffma(x, y, z) __cccc_tg_narrow_f(ffma, (x), (y), (z))
#define fsqrt(x) __cccc_tg_narrow_f(fsqrt, (x))
#define dadd(x, y) daddl((x), (y))
#define dsub(x, y) dsubl((x), (y))
#define dmul(x, y) dmull((x), (y))
#define ddiv(x, y) ddivl((x), (y))
#define dfma(x, y, z) dfmal((x), (y), (z))
#define dsqrt(x) dsqrtl((x))

/* <complex.h> defines most of these as macros for the double function. */
#undef carg
#undef cimag
#undef conj
#undef cproj
#undef creal
#define carg(x) __cccc_tg(carg, (x))
#define cimag(x) __cccc_tg(cimag, (x))
#define conj(x) __cccc_tg(conj, (x))
#define cproj(x) __cccc_tg(cproj, (x))
#define creal(x) __cccc_tg(creal, (x))

#endif /* __TGMATH_H */
