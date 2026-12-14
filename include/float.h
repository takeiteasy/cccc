/* float.h - floating point characteristics for CCCC C compiler */

#ifndef __FLOAT_H
#define __FLOAT_H

#define FLT_RADIX       2

#define FLT_MANT_DIG    24
#define DBL_MANT_DIG    53
#define LDBL_MANT_DIG   53

#define FLT_DIG         6
#define DBL_DIG         15
#define LDBL_DIG        15

#define FLT_MIN_EXP     (-125)
#define DBL_MIN_EXP     (-1021)
#define LDBL_MIN_EXP    (-1021)

#define FLT_MAX_EXP     128
#define DBL_MAX_EXP     1024
#define LDBL_MAX_EXP    1024

#define FLT_MAX_10_EXP  38
#define DBL_MAX_10_EXP  308
#define LDBL_MAX_10_EXP 308

#define FLT_MIN_10_EXP  (-37)
#define DBL_MIN_10_EXP  (-307)
#define LDBL_MIN_10_EXP (-307)

#define FLT_MAX         3.40282347e+38F
#define DBL_MAX         1.7976931348623157e+308
#define LDBL_MAX        1.7976931348623157e+308

#define FLT_MIN         1.17549435e-38F
#define DBL_MIN         2.2250738585072014e-308
#define LDBL_MIN        2.2250738585072014e-308

#define FLT_EPSILON     1.19209290e-07F
#define DBL_EPSILON     2.2204460492503131e-16
#define LDBL_EPSILON    2.2204460492503131e-16

/* C11 additions */
#define DECIMAL_DIG      17
#define FLT_EVAL_METHOD  0

#define FLT_HAS_SUBNORM  1
#define DBL_HAS_SUBNORM  1
#define LDBL_HAS_SUBNORM 1

#define FLT_TRUE_MIN     1.40129846e-45F
#define DBL_TRUE_MIN     4.9406564584124654e-324
#define LDBL_TRUE_MIN    4.9406564584124654e-324

#define FLT_DECIMAL_DIG  9
#define DBL_DECIMAL_DIG  17
#define LDBL_DECIMAL_DIG 17

/* C23 additions */
#define FLT_NORM_MAX  FLT_MAX
#define DBL_NORM_MAX  DBL_MAX
#define LDBL_NORM_MAX LDBL_MAX

#define FLT_SNAN      (__builtin_nansf(""))
#define DBL_SNAN      (__builtin_nans(""))
#define LDBL_SNAN     (__builtin_nansl(""))

/* Rounding mode as last set by fesetround() (<fenv.h>); required by C11 to
 * track the dynamic rounding mode rather than being a static constant.
 * Declared here (not via #include <fenv.h>) so <float.h> stays standalone.
 *
 * #1021: guarded on __CCCC__, same reasoning as include/math.h's matching
 * comment on isnan_f/etc -- an unconditional `extern` here would conflict
 * with the `static` definition serialize.c's native_accessor_shims emits
 * once __cccc_flt_rounds is used, when a real host compiler reprocesses
 * this replayed #include during a native build/--lowered. */
#ifdef __CCCC__
extern int __cccc_flt_rounds(void);
#endif
#define FLT_ROUNDS (__cccc_flt_rounds())

#if (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L) ||              \
    defined(__STDC_WANT_IEC_60559_TYPES_EXT__)
#define FLT16_MANT_DIG    __FLT16_MANT_DIG__
#define FLT16_DECIMAL_DIG __FLT16_DECIMAL_DIG__
#define FLT16_DIG         __FLT16_DIG__
#define FLT16_MIN_EXP     __FLT16_MIN_EXP__
#define FLT16_MIN_10_EXP  __FLT16_MIN_10_EXP__
#define FLT16_MAX_EXP     __FLT16_MAX_EXP__
#define FLT16_MAX_10_EXP  __FLT16_MAX_10_EXP__
#define FLT16_MAX         __FLT16_MAX__
#define FLT16_NORM_MAX    __FLT16_NORM_MAX__
#define FLT16_MIN         __FLT16_MIN__
#define FLT16_EPSILON     __FLT16_EPSILON__
#define FLT16_TRUE_MIN    __FLT16_DENORM_MIN__
#define FLT16_HAS_SUBNORM 1
#endif

#endif /* __FLOAT_H */
