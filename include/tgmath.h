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
