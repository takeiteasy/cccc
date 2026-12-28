// C23 <math.h> functions absent from some host libms: exp10, the pi-scaled
// trig family, the exp2m1/log2p1/pown/rootn family and the IEC 60559
// interchange functions. Compiled into the VM
// by src/stdlib/math.c and emitted verbatim as a native build/-m shim text, so
// both run the same code. Guest calls are renamed to __cccc_native_<name>.
//
// The text never includes <math.h> and only uses math through __builtin_*:
// native output already has a host or bundled math.h in scope, and a second
// one clashes. `l` variants narrow to double, since CCCC models long double
// as double; their pointers address 8-byte guest storage.
#include <fenv.h>
#include <stdint.h>
#include <string.h>

#if defined(__APPLE__)
// Private libm symbols, exported since macOS 10.9 but never declared.
extern double __exp10(double);
extern float __exp10f(float);
extern double __sinpi(double);
extern float __sinpif(float);
extern double __cospi(double);
extern float __cospif(float);
extern double __tanpi(double);
extern float __tanpif(float);
#elif defined(__GLIBC__)
// Declared by glibc's math.h only under _GNU_SOURCE.
extern double exp10(double);
extern float exp10f(float);
#endif

#define __CCCC_C23_PI  3.14159265358979323846
#define __CCCC_C23_PIf 3.14159265358979323846f

// ---- exp10 ----

static inline double __cccc_native_exp10(double x) {
#if defined(__APPLE__)
    return __exp10(x);
#elif defined(__GLIBC__)
    return exp10(x);
#else
    return __builtin_pow(10.0, x);
#endif
}
static inline float __cccc_native_exp10f(float x) {
#if defined(__APPLE__)
    return __exp10f(x);
#elif defined(__GLIBC__)
    return exp10f(x);
#else
    return __builtin_powf(10.0f, x);
#endif
}

// ---- sinpi/cospi/tanpi ----
// Integer and half-integer arguments are special-cased so results are exact
// (sin(x * pi) is not, because pi itself is rounded).

static inline double __cccc_native_sinpi(double x) {
#if defined(__APPLE__)
    return __sinpi(x);
#else
    double r = __builtin_fmod(x, 2.0);
    if (r == 0.0 || r == 1.0 || r == -1.0)
        return __builtin_copysign(0.0, x);
    if (r == 0.5 || r == -1.5)
        return 1.0;
    if (r == -0.5 || r == 1.5)
        return -1.0;
    return __builtin_sin(x * __CCCC_C23_PI);
#endif
}
static inline float __cccc_native_sinpif(float x) {
#if defined(__APPLE__)
    return __sinpif(x);
#else
    float r = __builtin_fmodf(x, 2.0f);
    if (r == 0.0f || r == 1.0f || r == -1.0f)
        return __builtin_copysignf(0.0f, x);
    if (r == 0.5f || r == -1.5f)
        return 1.0f;
    if (r == -0.5f || r == 1.5f)
        return -1.0f;
    return __builtin_sinf(x * __CCCC_C23_PIf);
#endif
}
static inline double __cccc_native_cospi(double x) {
#if defined(__APPLE__)
    return __cospi(x);
#else
    double r = __builtin_fmod(x, 2.0);
    if (r < 0.0)
        r += 2.0;
    if (r == 0.0)
        return 1.0;
    if (r == 1.0)
        return -1.0;
    if (r == 0.5 || r == 1.5)
        return 0.0;
    return __builtin_cos(x * __CCCC_C23_PI);
#endif
}
static inline float __cccc_native_cospif(float x) {
#if defined(__APPLE__)
    return __cospif(x);
#else
    float r = __builtin_fmodf(x, 2.0f);
    if (r < 0.0f)
        r += 2.0f;
    if (r == 0.0f)
        return 1.0f;
    if (r == 1.0f)
        return -1.0f;
    if (r == 0.5f || r == 1.5f)
        return 0.0f;
    return __builtin_cosf(x * __CCCC_C23_PIf);
#endif
}
static inline double __cccc_native_tanpi(double x) {
#if defined(__APPLE__)
    return __tanpi(x);
#else
    if (__builtin_fmod(x, 1.0) == 0.0)
        return __builtin_copysign(0.0, x);
    return __builtin_tan(x * __CCCC_C23_PI);
#endif
}
static inline float __cccc_native_tanpif(float x) {
#if defined(__APPLE__)
    return __tanpif(x);
#else
    if (__builtin_fmodf(x, 1.0f) == 0.0f)
        return __builtin_copysignf(0.0f, x);
    return __builtin_tanf(x * __CCCC_C23_PIf);
#endif
}

// ---- asinpi/acospi/atanpi/atan2pi ----

static inline double __cccc_native_asinpi(double x) {
    return __builtin_asin(x) / __CCCC_C23_PI;
}
static inline float __cccc_native_asinpif(float x) {
    return __builtin_asinf(x) / __CCCC_C23_PIf;
}
static inline double __cccc_native_acospi(double x) {
    return __builtin_acos(x) / __CCCC_C23_PI;
}
static inline float __cccc_native_acospif(float x) {
    return __builtin_acosf(x) / __CCCC_C23_PIf;
}
static inline double __cccc_native_atanpi(double x) {
    return __builtin_atan(x) / __CCCC_C23_PI;
}
static inline float __cccc_native_atanpif(float x) {
    return __builtin_atanf(x) / __CCCC_C23_PIf;
}
static inline double __cccc_native_atan2pi(double y, double x) {
    return __builtin_atan2(y, x) / __CCCC_C23_PI;
}
static inline float __cccc_native_atan2pif(float y, float x) {
    return __builtin_atan2f(y, x) / __CCCC_C23_PIf;
}

// ---- bit patterns ----

static inline uint64_t __cccc_c23_d2b(double x) {
    uint64_t u;
    memcpy(&u, &x, 8);
    return u;
}
static inline double __cccc_c23_b2d(uint64_t u) {
    double x;
    memcpy(&x, &u, 8);
    return x;
}
static inline uint32_t __cccc_c23_f2b(float x) {
    uint32_t u;
    memcpy(&u, &x, 4);
    return u;
}
static inline float __cccc_c23_b2f(uint32_t u) {
    float x;
    memcpy(&x, &u, 4);
    return x;
}

// The payload is every significand bit below the quiet bit.
#define __CCCC_C23_DBL_QUIET_BIT   0x0008000000000000ULL
#define __CCCC_C23_DBL_PAYLOAD_MAX 0x0007FFFFFFFFFFFFULL
#define __CCCC_C23_DBL_MANT_MASK   0x000FFFFFFFFFFFFFULL
#define __CCCC_C23_FLT_QUIET_BIT   0x00400000U
#define __CCCC_C23_FLT_PAYLOAD_MAX 0x003FFFFFU
#define __CCCC_C23_FLT_MANT_MASK   0x007FFFFFU

// ---- fmaximum/fminimum family ----
// Unlike fmax/fmin these propagate NaN and order -0 below +0. The _num
// variants return the other operand for a single NaN; the _mag variants
// compare magnitudes and fall back to the non-mag function on a tie.

#define __CCCC_C23_FMAXIMUM_FAMILY(SUF, T, FABS)                               \
    static inline T __cccc_native_fmaximum##SUF(T x, T y) {                    \
        if (__builtin_isnan(x))                                                \
            return x;                                                          \
        if (__builtin_isnan(y))                                                \
            return y;                                                          \
        if (x == y)                                                            \
            return (__builtin_signbit(x) && !__builtin_signbit(y)) ? y : x;    \
        return x > y ? x : y;                                                  \
    }                                                                          \
    static inline T __cccc_native_fminimum##SUF(T x, T y) {                    \
        if (__builtin_isnan(x))                                                \
            return x;                                                          \
        if (__builtin_isnan(y))                                                \
            return y;                                                          \
        if (x == y)                                                            \
            return (__builtin_signbit(x) && !__builtin_signbit(y)) ? x : y;    \
        return x < y ? x : y;                                                  \
    }                                                                          \
    static inline T __cccc_native_fmaximum_num##SUF(T x, T y) {                \
        if (__builtin_isnan(x) && __builtin_isnan(y))                          \
            return x;                                                          \
        if (__builtin_isnan(x))                                                \
            return y;                                                          \
        if (__builtin_isnan(y))                                                \
            return x;                                                          \
        return __cccc_native_fmaximum##SUF(x, y);                              \
    }                                                                          \
    static inline T __cccc_native_fminimum_num##SUF(T x, T y) {                \
        if (__builtin_isnan(x) && __builtin_isnan(y))                          \
            return x;                                                          \
        if (__builtin_isnan(x))                                                \
            return y;                                                          \
        if (__builtin_isnan(y))                                                \
            return x;                                                          \
        return __cccc_native_fminimum##SUF(x, y);                              \
    }                                                                          \
    static inline T __cccc_native_fmaximum_mag##SUF(T x, T y) {                \
        if (__builtin_isnan(x))                                                \
            return x;                                                          \
        if (__builtin_isnan(y))                                                \
            return y;                                                          \
        T ax = FABS(x), ay = FABS(y);                                          \
        if (ax == ay)                                                          \
            return __cccc_native_fmaximum##SUF(x, y);                          \
        return ax > ay ? x : y;                                                \
    }                                                                          \
    static inline T __cccc_native_fminimum_mag##SUF(T x, T y) {                \
        if (__builtin_isnan(x))                                                \
            return x;                                                          \
        if (__builtin_isnan(y))                                                \
            return y;                                                          \
        T ax = FABS(x), ay = FABS(y);                                          \
        if (ax == ay)                                                          \
            return __cccc_native_fminimum##SUF(x, y);                          \
        return ax < ay ? x : y;                                                \
    }                                                                          \
    static inline T __cccc_native_fmaximum_mag_num##SUF(T x, T y) {            \
        if (__builtin_isnan(x) && __builtin_isnan(y))                          \
            return x;                                                          \
        if (__builtin_isnan(x))                                                \
            return y;                                                          \
        if (__builtin_isnan(y))                                                \
            return x;                                                          \
        return __cccc_native_fmaximum_mag##SUF(x, y);                          \
    }                                                                          \
    static inline T __cccc_native_fminimum_mag_num##SUF(T x, T y) {            \
        if (__builtin_isnan(x) && __builtin_isnan(y))                          \
            return x;                                                          \
        if (__builtin_isnan(x))                                                \
            return y;                                                          \
        if (__builtin_isnan(y))                                                \
            return x;                                                          \
        return __cccc_native_fminimum_mag##SUF(x, y);                          \
    }

__CCCC_C23_FMAXIMUM_FAMILY(, double, __builtin_fabs)
__CCCC_C23_FMAXIMUM_FAMILY(f, float, __builtin_fabsf)

// ---- totalorder/totalordermag ----
// Flip every bit of a negative pattern and only the sign bit of a positive
// one; the keys then compare as unsigned integers in IEEE totalOrder,
// signaling NaNs included (hence the pointer parameters).

static inline uint64_t __cccc_c23_order_key64(uint64_t u) {
    return u ^ ((u & 0x8000000000000000ULL) ? 0xFFFFFFFFFFFFFFFFULL
                                            : 0x8000000000000000ULL);
}
static inline uint32_t __cccc_c23_order_key32(uint32_t u) {
    return u ^ ((u & 0x80000000U) ? 0xFFFFFFFFU : 0x80000000U);
}

static inline int __cccc_native_totalorder(const double *x, const double *y) {
    return __cccc_c23_order_key64(__cccc_c23_d2b(*x)) <=
           __cccc_c23_order_key64(__cccc_c23_d2b(*y));
}
static inline int __cccc_native_totalorderf(const float *x, const float *y) {
    return __cccc_c23_order_key32(__cccc_c23_f2b(*x)) <=
           __cccc_c23_order_key32(__cccc_c23_f2b(*y));
}
static inline int __cccc_native_totalordermag(const double *x,
                                              const double *y) {
    return __cccc_c23_order_key64(__cccc_c23_d2b(*x) & ~(1ULL << 63)) <=
           __cccc_c23_order_key64(__cccc_c23_d2b(*y) & ~(1ULL << 63));
}
static inline int __cccc_native_totalordermagf(const float *x, const float *y) {
    return __cccc_c23_order_key32(__cccc_c23_f2b(*x) & ~(1U << 31)) <=
           __cccc_c23_order_key32(__cccc_c23_f2b(*y) & ~(1U << 31));
}

// ---- canonicalize ----
// binary32/binary64 have no non-canonical encodings.

static inline int __cccc_native_canonicalize(double *cx, const double *x) {
    *cx = *x;
    return 0;
}
static inline int __cccc_native_canonicalizef(float *cx, const float *x) {
    *cx = *x;
    return 0;
}

// ---- getpayload/setpayload/setpayloadsig ----
// On failure the destination is zeroed, as setpayload(3) specifies. A
// signaling NaN needs a nonzero payload: with the quiet bit clear, a zero
// significand is infinity.

static inline double __cccc_native_getpayload(const double *x) {
    if (!__builtin_isnan(*x))
        return -1.0;
    return (double)(__cccc_c23_d2b(*x) & __CCCC_C23_DBL_PAYLOAD_MAX);
}
static inline float __cccc_native_getpayloadf(const float *x) {
    if (!__builtin_isnan(*x))
        return -1.0f;
    return (float)(__cccc_c23_f2b(*x) & __CCCC_C23_FLT_PAYLOAD_MAX);
}

static inline int __cccc_c23_setpayload(double *x, double payload, int quiet) {
    if (!(payload >= 0.0) || payload > (double)__CCCC_C23_DBL_PAYLOAD_MAX ||
        payload != (double)(uint64_t)payload ||
        (!quiet && (uint64_t)payload == 0)) {
        *x = 0.0;
        return 1;
    }
    uint64_t bits = 0x7FF0000000000000ULL | (uint64_t)payload;
    if (quiet)
        bits |= __CCCC_C23_DBL_QUIET_BIT;
    *x = __cccc_c23_b2d(bits);
    return 0;
}
static inline int __cccc_c23_setpayloadf(float *x, float payload, int quiet) {
    if (!(payload >= 0.0f) || payload > (float)__CCCC_C23_FLT_PAYLOAD_MAX ||
        payload != (float)(uint32_t)payload ||
        (!quiet && (uint32_t)payload == 0)) {
        *x = 0.0f;
        return 1;
    }
    uint32_t bits = 0x7F800000U | (uint32_t)payload;
    if (quiet)
        bits |= __CCCC_C23_FLT_QUIET_BIT;
    *x = __cccc_c23_b2f(bits);
    return 0;
}
static inline int __cccc_native_setpayload(double *x, double payload) {
    return __cccc_c23_setpayload(x, payload, 1);
}
static inline int __cccc_native_setpayloadf(float *x, float payload) {
    return __cccc_c23_setpayloadf(x, payload, 1);
}
static inline int __cccc_native_setpayloadsig(double *x, double payload) {
    return __cccc_c23_setpayload(x, payload, 0);
}
static inline int __cccc_native_setpayloadsigf(float *x, float payload) {
    return __cccc_c23_setpayloadf(x, payload, 0);
}

// ---- llogb ----
// FP_ILOGB0/FP_ILOGBNAN widen unchanged.

static inline long __cccc_native_llogb(double x) {
    return __builtin_ilogb(x);
}
static inline long __cccc_native_llogbf(float x) {
    return __builtin_ilogbf(x);
}

// ---- fromfp/ufromfp/fromfpx/ufromfpx ----
// Round x in direction `rnd` (include/math.h's FP_INT_* values) and return
// it if it fits in `width` bits, else raise FE_INVALID and return 0. The x
// variants also raise FE_INEXACT when rounding changed the value. These use
// the TS 18661-1 integer-returning signature that include/math.h declares.

static inline double __cccc_c23_round_by_direction(double x, int rnd) {
    switch (rnd) {
        case 0:  /* FP_INT_UPWARD */
            return __builtin_ceil(x);
        case 1:  /* FP_INT_DOWNWARD */
            return __builtin_floor(x);
        case 2:  /* FP_INT_TOWARDZERO */
            return __builtin_trunc(x);
        case 3:  /* FP_INT_TONEARESTFROMZERO */
            return __builtin_round(x);
        default: /* FP_INT_TONEAREST */
            return __builtin_rint(x);
    }
}

static inline long long __cccc_c23_fromfp(double x, int rnd, unsigned int width,
                                          int is_unsigned, int extended) {
    if (__builtin_isnan(x) || __builtin_isinf(x) || width == 0) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    double r = __cccc_c23_round_by_direction(x, rnd);
    double lo, hi;
    if (is_unsigned) {
        lo = 0.0;
        hi = width >= 64 ? 18446744073709551615.0
                         : __builtin_ldexp(1.0, (int)width) - 1.0;
    } else {
        hi = width >= 64 ? 9223372036854775807.0
                         : __builtin_ldexp(1.0, (int)width - 1) - 1.0;
        lo = width >= 64 ? -9223372036854775808.0
                         : -__builtin_ldexp(1.0, (int)width - 1);
    }
    if (r < lo || r > hi) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    if (extended && r != x)
        feraiseexcept(FE_INEXACT);
    return is_unsigned ? (long long)(uint64_t)r : (long long)(int64_t)r;
}

#define __CCCC_C23_FROMFP(NAME, RET, T, UNS, EXT)                              \
    static inline RET __cccc_native_##NAME(T x, int rnd, unsigned int width) { \
        return (RET)__cccc_c23_fromfp((double)x, rnd, width, UNS, EXT);        \
    }
__CCCC_C23_FROMFP(fromfp, intmax_t, double, 0, 0)
__CCCC_C23_FROMFP(fromfpf, intmax_t, float, 0, 0)
__CCCC_C23_FROMFP(fromfpl, intmax_t, long double, 0, 0)
__CCCC_C23_FROMFP(ufromfp, uintmax_t, double, 1, 0)
__CCCC_C23_FROMFP(ufromfpf, uintmax_t, float, 1, 0)
__CCCC_C23_FROMFP(ufromfpl, uintmax_t, long double, 1, 0)
__CCCC_C23_FROMFP(fromfpx, intmax_t, double, 0, 1)
__CCCC_C23_FROMFP(fromfpxf, intmax_t, float, 0, 1)
__CCCC_C23_FROMFP(fromfpxl, intmax_t, long double, 0, 1)
__CCCC_C23_FROMFP(ufromfpx, uintmax_t, double, 1, 1)
__CCCC_C23_FROMFP(ufromfpxf, uintmax_t, float, 1, 1)
__CCCC_C23_FROMFP(ufromfpxl, uintmax_t, long double, 1, 1)
#undef __CCCC_C23_FROMFP

// ---- roundeven / nextup / nextdown ----

static inline double __cccc_native_roundeven(double x) {
    if (x != x)
        return x + x; // quiet
    if (!(__builtin_fabs(x) < 4503599627370496.0))
        return x;
    double t = __builtin_trunc(x), d = __builtin_fabs(x - t);
    if (d > 0.5 || (d == 0.5 && ((long long)t & 1)))
        return t + (x < 0 ? -1.0 : 1.0);
    return t;
}
static inline float __cccc_native_roundevenf(float x) {
    return (float)__cccc_native_roundeven((double)x);
}

static inline double __cccc_native_nextup(double x) {
    if (x != x)
        return x + x;
    uint64_t u = __cccc_c23_d2b(x);
    if (u == 0x7FF0000000000000ULL)
        return x;
    if (!(u << 1))
        return __cccc_c23_b2d(1);
    return __cccc_c23_b2d((u >> 63) ? u - 1 : u + 1);
}
static inline float __cccc_native_nextupf(float x) {
    if (x != x)
        return x + x;
    uint32_t u = __cccc_c23_f2b(x);
    if (u == 0x7F800000U)
        return x;
    if (!(u << 1))
        return __cccc_c23_b2f(1);
    return __cccc_c23_b2f((u >> 31) ? u - 1 : u + 1);
}
static inline double __cccc_native_nextdown(double x) {
    return -__cccc_native_nextup(-x);
}
static inline float __cccc_native_nextdownf(float x) {
    return -__cccc_native_nextupf(-x);
}

// ---- narrowing arithmetic ----
// fadd and friends round the exact result once, to float. Rounding the double
// result to float would round twice, so the double is first made odd when it
// is inexact (round to odd): with 53 bits against 24 the float rounding then
// sees the exact value's side of every halfway point. `e` is the exact error
// of `s`; only its sign and whether it is zero matter.
static inline double __cccc_c23_rto(double s, double e) {
    uint64_t u = __cccc_c23_d2b(s);
    if (e == 0 || s == 0 || (u & 1) ||
        (u & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL)
        return s;
    return __cccc_c23_b2d((e > 0) == (s > 0) ? u + 1 : u - 1);
}
static inline double __cccc_c23_rto_add(double x, double y) {
    double s = x + y;
    if (!__builtin_isfinite(s))
        return s;
    double bb = s - x;
    return __cccc_c23_rto(s, (x - (s - bb)) + (y - bb));
}

static inline float __cccc_native_fadd(double x, double y) {
    return (float)__cccc_c23_rto_add(x, y);
}
static inline float __cccc_native_fsub(double x, double y) {
    return (float)__cccc_c23_rto_add(x, -y);
}
static inline float __cccc_native_fmul(double x, double y) {
    double p = x * y;
    if (!__builtin_isfinite(p))
        return (float)p;
    return (float)__cccc_c23_rto(p, __builtin_fma(x, y, -p));
}
static inline float __cccc_native_fdiv(double x, double y) {
    double q = x / y;
    if (!__builtin_isfinite(q) || y == 0)
        return (float)q;
    double r = __builtin_fma(-q, y, x);
    return (float)__cccc_c23_rto(q, y > 0 ? r : -r);
}
static inline float __cccc_native_fsqrt(double x) {
    double s = __builtin_sqrt(x);
    if (!__builtin_isfinite(s) || s == 0)
        return (float)s;
    return (float)__cccc_c23_rto(s, __builtin_fma(-s, s, x));
}
// x * y + z with the product kept exact (Boldo and Melquiond).
static inline float __cccc_native_ffma(double x, double y, double z) {
    double ph = x * y;
    if (!__builtin_isfinite(ph) || !__builtin_isfinite(z))
        return (float)__builtin_fma(x, y, z);
    if (x == 0 || y == 0)
        return (float)(z + ph);
    // A product this small only decides which way z rounds.
    if (__builtin_fabs(ph) < 0x1p-960)
        return z == 0 ? (float)ph
                      : (float)__cccc_c23_rto(z, (x < 0) != (y < 0) ? -1.0 : 1.0);
    double pl = __builtin_fma(x, y, -ph);
    double th = z + ph, bb = th - z;
    double tl = (z - (th - bb)) + (ph - bb);
    double v  = __cccc_c23_rto_add(tl, pl);
    return (float)__cccc_c23_rto_add(th, v);
}

// The double results of long double arguments, which CCCC models as double.
static inline double __cccc_c23_dadd(double x, double y) { return x + y; }
static inline double __cccc_c23_dsub(double x, double y) { return x - y; }
static inline double __cccc_c23_dmul(double x, double y) { return x * y; }
static inline double __cccc_c23_ddiv(double x, double y) { return x / y; }
static inline double __cccc_c23_dfma(double x, double y, double z) {
    return __builtin_fma(x, y, z);
}
static inline double __cccc_c23_dsqrt(double x) { return __builtin_sqrt(x); }

// ---- exp2m1/exp10m1/log2p1/log10p1/logp1/rsqrt/powr, pown/rootn/compoundn ----
// Arguments near zero go through expm1/log1p so they keep their precision.
// The float variants round the double result.

#define __CCCC_C23_LN2  0.693147180559945309417232121458176568
#define __CCCC_C23_LN10 2.302585092994045684017991454684364208

static inline double __cccc_c23_invalid(void) {
    feraiseexcept(FE_INVALID);
    return __builtin_nan("");
}
static inline double __cccc_c23_pole(void) {
    feraiseexcept(FE_DIVBYZERO);
    return __builtin_inf();
}

static inline double __cccc_native_exp2m1(double x) {
    if (__builtin_fabs(x) < 1.0)
        return __builtin_expm1(x * __CCCC_C23_LN2);
    return __builtin_exp2(x) - 1.0;
}
static inline double __cccc_native_exp10m1(double x) {
    if (__builtin_fabs(x) < 1.0)
        return __builtin_expm1(x * __CCCC_C23_LN10);
    return __cccc_native_exp10(x) - 1.0;
}
static inline double __cccc_native_log2p1(double x) {
    if (x >= 1.0)
        return __builtin_log2(1.0 + x);
    return __builtin_log1p(x) / __CCCC_C23_LN2;
}
static inline double __cccc_native_log10p1(double x) {
    if (x >= 1.0)
        return __builtin_log10(1.0 + x);
    return __builtin_log1p(x) / __CCCC_C23_LN10;
}
static inline double __cccc_native_logp1(double x) { return __builtin_log1p(x); }
static inline double __cccc_native_rsqrt(double x) {
    return 1.0 / __builtin_sqrt(x);
}

static inline double __cccc_native_powr(double x, double y) {
    if (__builtin_isnan(x) || __builtin_isnan(y))
        return __builtin_nan("");
    if (x < 0.0)
        return __cccc_c23_invalid();
    if (x == 0.0) {
        if (y == 0.0)
            return __cccc_c23_invalid();
        return y > 0.0 ? 0.0 : (y == -__builtin_inf() ? __builtin_inf()
                                                       : __cccc_c23_pole());
    }
    if (x == __builtin_inf()) {
        if (y == 0.0)
            return __cccc_c23_invalid();
        return y > 0.0 ? x : 0.0;
    }
    if (x == 1.0)
        return __builtin_isinf(y) ? __cccc_c23_invalid() : 1.0;
    if (y == 0.0)
        return 1.0;
    return __builtin_pow(x, y);
}

// The sign follows the parity of n, so a huge n that a double cannot hold
// exactly still gets the right one.
static inline double __cccc_native_pown(double x, long long n) {
    if (n == 0)
        return 1.0;
    double r = __builtin_pow(__builtin_fabs(x), (double)n);
    return (__builtin_signbit(x) && (n & 1)) ? -r : r;
}

// ax^(1/m) for m >= 1, with one Newton step to undo the rounding of 1/m (and
// of a libm cbrt that is not exact for perfect cubes).
static inline double __cccc_c23_rootn_pos(double ax, unsigned long long m) {
    if (m == 1)
        return ax;
    if (m == 2)
        return __builtin_sqrt(ax);
    double dm = (double)m;
    double r = m == 3 ? __builtin_cbrt(ax) : __builtin_pow(ax, 1.0 / dm);
    if (r > 0.0 && r < __builtin_inf() && m <= 1048576ULL)
        r += (ax / __builtin_pow(r, dm - 1.0) - r) / dm;
    return r;
}
static inline double __cccc_native_rootn(double x, long long n) {
    if (n == 0)
        return __cccc_c23_invalid();
    unsigned long long m =
        n < 0 ? 0ULL - (unsigned long long)n : (unsigned long long)n;
    int odd = (int)(m & 1);
    if (x < 0.0 && !odd)
        return __cccc_c23_invalid();
    double r = __cccc_c23_rootn_pos(__builtin_fabs(x), m);
    if (n < 0)
        r = (r == 0.0) ? __cccc_c23_pole() : 1.0 / r;
    return (__builtin_signbit(x) && odd) ? -r : r;
}

static inline double __cccc_native_compoundn(double x, long long n) {
    if (x < -1.0)
        return __cccc_c23_invalid();
    if (n == 0)
        return 1.0;
    if (__builtin_isnan(x))
        return x;
    if (x == -1.0)
        return n > 0 ? 0.0 : __cccc_c23_pole();
    if (__builtin_fabs(x) < 0.5)
        return __builtin_exp((double)n * __builtin_log1p(x));
    return __builtin_pow(1.0 + x, (double)n);
}

#define __CCCC_C23_F1(NAME)                                                    \
    static inline float __cccc_native_##NAME##f(float x) {                     \
        return (float)__cccc_native_##NAME((double)x);                         \
    }
#define __CCCC_C23_F2(NAME)                                                    \
    static inline float __cccc_native_##NAME##f(float x, float y) {            \
        return (float)__cccc_native_##NAME((double)x, (double)y);              \
    }
#define __CCCC_C23_FN(NAME)                                                    \
    static inline float __cccc_native_##NAME##f(float x, long long n) {        \
        return (float)__cccc_native_##NAME((double)x, n);                      \
    }
__CCCC_C23_F1(exp2m1)
__CCCC_C23_F1(exp10m1)
__CCCC_C23_F1(log2p1)
__CCCC_C23_F1(log10p1)
__CCCC_C23_F1(logp1)
__CCCC_C23_F1(rsqrt)
__CCCC_C23_F2(powr)
__CCCC_C23_FN(pown)
__CCCC_C23_FN(rootn)
__CCCC_C23_FN(compoundn)
#undef __CCCC_C23_F1
#undef __CCCC_C23_F2
#undef __CCCC_C23_FN

// ---- long double variants ----

#define __CCCC_C23_LN(NAME)                                                    \
    static inline long double __cccc_native_##NAME##l(long double x,           \
                                                      long long n) {           \
        return __cccc_native_##NAME((double)x, n);                             \
    }
__CCCC_C23_LN(pown)
__CCCC_C23_LN(rootn)
__CCCC_C23_LN(compoundn)
#undef __CCCC_C23_LN

#define __CCCC_C23_L1(NAME)                                                  \
    static inline long double __cccc_native_##NAME##l(long double x) {         \
        return __cccc_native_##NAME((double)x);                                \
    }
#define __CCCC_C23_L2(NAME)                                                    \
    static inline long double __cccc_native_##NAME##l(long double x,           \
                                                      long double y) {         \
        return __cccc_native_##NAME((double)x, (double)y);                     \
    }
__CCCC_C23_L1(exp10)
__CCCC_C23_L1(exp2m1)
__CCCC_C23_L1(exp10m1)
__CCCC_C23_L1(log2p1)
__CCCC_C23_L1(log10p1)
__CCCC_C23_L1(logp1)
__CCCC_C23_L1(rsqrt)
__CCCC_C23_L1(sinpi)
__CCCC_C23_L1(cospi)
__CCCC_C23_L1(tanpi)
__CCCC_C23_L1(asinpi)
__CCCC_C23_L1(acospi)
__CCCC_C23_L1(atanpi)
__CCCC_C23_L2(atan2pi)
__CCCC_C23_L2(powr)
__CCCC_C23_L2(fmaximum)
__CCCC_C23_L2(fminimum)
__CCCC_C23_L2(fmaximum_num)
__CCCC_C23_L2(fminimum_num)
__CCCC_C23_L2(fmaximum_mag)
__CCCC_C23_L2(fminimum_mag)
__CCCC_C23_L2(fmaximum_mag_num)
__CCCC_C23_L2(fminimum_mag_num)
#undef __CCCC_C23_L1
#undef __CCCC_C23_L2

static inline long double __cccc_native_roundevenl(long double x) {
    return __cccc_native_roundeven((double)x);
}
static inline long double __cccc_native_nextupl(long double x) {
    return __cccc_native_nextup((double)x);
}
static inline long double __cccc_native_nextdownl(long double x) {
    return __cccc_native_nextdown((double)x);
}
#define __CCCC_C23_NARROW2(F, D)                                               \
    static inline float __cccc_native_##F##l(long double x, long double y) {   \
        return __cccc_native_##F((double)x, (double)y);                        \
    }                                                                          \
    static inline double __cccc_native_##D##l(long double x, long double y) {  \
        return __cccc_c23_##D((double)x, (double)y);                           \
    }
__CCCC_C23_NARROW2(fadd, dadd)
__CCCC_C23_NARROW2(fsub, dsub)
__CCCC_C23_NARROW2(fmul, dmul)
__CCCC_C23_NARROW2(fdiv, ddiv)
#undef __CCCC_C23_NARROW2
static inline float __cccc_native_ffmal(long double x, long double y,
                                        long double z) {
    return __cccc_native_ffma((double)x, (double)y, (double)z);
}
static inline double __cccc_native_dfmal(long double x, long double y,
                                         long double z) {
    return __cccc_c23_dfma((double)x, (double)y, (double)z);
}
static inline float __cccc_native_fsqrtl(long double x) {
    return __cccc_native_fsqrt((double)x);
}
static inline double __cccc_native_dsqrtl(long double x) {
    return __cccc_c23_dsqrt((double)x);
}

// ---- long double payload and ordering ----
// These read the host's long double encoding: binary64 (macOS aarch64),
// x87 extended (x86_64) or binary128 (Linux aarch64). The bits are viewed
// as hi:lo with the sign at bit 63 of hi, the 15-bit exponent below it and
// the significand after, so one body orders and builds NaNs for all three.
// x87 keeps an explicit integer bit at bit 47 of hi, which binary128 lacks.
// The payload range matches the double functions.

#if __LDBL_MANT_DIG__ == 53

static inline int __cccc_native_totalorderl(const long double *x,
                                            const long double *y) {
    return __cccc_native_totalorder((const double *)x, (const double *)y);
}
static inline int __cccc_native_totalordermagl(const long double *x,
                                               const long double *y) {
    return __cccc_native_totalordermag((const double *)x, (const double *)y);
}
static inline int __cccc_native_canonicalizel(long double       *cx,
                                              const long double *x) {
    return __cccc_native_canonicalize((double *)cx, (const double *)x);
}
static inline long double __cccc_native_getpayloadl(const long double *x) {
    return __cccc_native_getpayload((const double *)x);
}
static inline int __cccc_native_setpayloadl(long double *x,
                                            long double  payload) {
    return __cccc_native_setpayload((double *)x, (double)payload);
}
static inline int __cccc_native_setpayloadsigl(long double *x,
                                               long double  payload) {
    return __cccc_native_setpayloadsig((double *)x, (double)payload);
}

#elif __LDBL_MANT_DIG__ == 64 || __LDBL_MANT_DIG__ == 113

typedef struct {
    uint64_t hi, lo;
} __cccc_c23_ldbits;

#define __CCCC_C23_LD_EXP 0x7FFF000000000000ULL
#define __CCCC_C23_LD_SIGN 0x8000000000000000ULL
#if __LDBL_MANT_DIG__ == 64
#define __CCCC_C23_LD_INT   0x0000800000000000ULL
#define __CCCC_C23_LD_QUIET 0x0000400000000000ULL
#else
#define __CCCC_C23_LD_INT   0ULL
#define __CCCC_C23_LD_QUIET 0x0000800000000000ULL
#endif

static inline __cccc_c23_ldbits __cccc_c23_ld2b(const long double *x) {
    __cccc_c23_ldbits b;
#if __LDBL_MANT_DIG__ == 64
    uint64_t m;
    uint16_t se;
    __builtin_memcpy(&m, x, 8);
    __builtin_memcpy(&se, (const char *)x + 8, 2);
    b.hi = ((uint64_t)se << 48) | (m >> 16);
    b.lo = m << 48;
#else
    __builtin_memcpy(&b.lo, x, 8);
    __builtin_memcpy(&b.hi, (const char *)x + 8, 8);
#endif
    return b;
}

static inline void __cccc_c23_b2ld(long double *x, __cccc_c23_ldbits b) {
    long double v = 0.0L;
    __builtin_memcpy(x, &v, sizeof v);
#if __LDBL_MANT_DIG__ == 64
    uint64_t m  = (b.hi << 16) | (b.lo >> 48);
    uint16_t se = (uint16_t)(b.hi >> 48);
    __builtin_memcpy(x, &m, 8);
    __builtin_memcpy((char *)x + 8, &se, 2);
#else
    __builtin_memcpy(x, &b.lo, 8);
    __builtin_memcpy((char *)x + 8, &b.hi, 8);
#endif
}

// Keys compare as unsigned hi:lo, as __cccc_c23_order_key64 does for double.
static inline __cccc_c23_ldbits __cccc_c23_ld_key(__cccc_c23_ldbits b) {
    uint64_t flip = (b.hi & __CCCC_C23_LD_SIGN) ? ~0ULL : 0ULL;
    b.hi ^= flip ^ (flip ? 0 : __CCCC_C23_LD_SIGN);
    b.lo ^= flip;
    return b;
}
static inline int __cccc_c23_ld_key_le(__cccc_c23_ldbits a,
                                       __cccc_c23_ldbits b) {
    return a.hi < b.hi || (a.hi == b.hi && a.lo <= b.lo);
}

static inline int __cccc_native_totalorderl(const long double *x,
                                            const long double *y) {
    return __cccc_c23_ld_key_le(__cccc_c23_ld_key(__cccc_c23_ld2b(x)),
                                __cccc_c23_ld_key(__cccc_c23_ld2b(y)));
}
static inline int __cccc_native_totalordermagl(const long double *x,
                                               const long double *y) {
    __cccc_c23_ldbits a = __cccc_c23_ld2b(x), b = __cccc_c23_ld2b(y);
    a.hi &= ~__CCCC_C23_LD_SIGN;
    b.hi &= ~__CCCC_C23_LD_SIGN;
    return __cccc_c23_ld_key_le(__cccc_c23_ld_key(a), __cccc_c23_ld_key(b));
}

// An x87 value with the integer bit clear below the all-ones or non-zero
// exponent (pseudo-NaN, pseudo-infinity, unnormal) has no valid meaning.
static inline int __cccc_native_canonicalizel(long double       *cx,
                                              const long double *x) {
#if __LDBL_MANT_DIG__ == 64
    __cccc_c23_ldbits b = __cccc_c23_ld2b(x);
    if ((b.hi & __CCCC_C23_LD_EXP) && !(b.hi & __CCCC_C23_LD_INT)) {
        *cx = __builtin_nanl("");
        return 1;
    }
#endif
    *cx = *x;
    return 0;
}

static inline long double __cccc_native_getpayloadl(const long double *x) {
    if (!__builtin_isnan(*x))
        return -1.0L;
    __cccc_c23_ldbits b = __cccc_c23_ld2b(x);
#if __LDBL_MANT_DIG__ == 64
    return (long double)(((b.hi & 0x00003FFFFFFFFFFFULL) << 16) |
                         (b.lo >> 48));
#else
    return (long double)(b.hi & 0x00007FFFFFFFFFFFULL) *
               18446744073709551616.0L +
           (long double)b.lo;
#endif
}

static inline int __cccc_c23_setpayloadl(long double *x, long double payload,
                                         int quiet) {
    if (!(payload >= 0.0L) ||
        payload > (long double)__CCCC_C23_DBL_PAYLOAD_MAX ||
        payload != (long double)(uint64_t)payload ||
        (!quiet && (uint64_t)payload == 0)) {
        *x = 0.0L;
        return 1;
    }
    __cccc_c23_ldbits b;
    b.hi = __CCCC_C23_LD_EXP | __CCCC_C23_LD_INT |
           (quiet ? __CCCC_C23_LD_QUIET : 0);
    b.lo = 0;
    uint64_t p = (uint64_t)payload;
#if __LDBL_MANT_DIG__ == 64
    b.hi |= p >> 16;
    b.lo = p << 48;
#else
    b.lo = p;
#endif
    __cccc_c23_b2ld(x, b);
    return 0;
}
static inline int __cccc_native_setpayloadl(long double *x,
                                            long double  payload) {
    return __cccc_c23_setpayloadl(x, payload, 1);
}
static inline int __cccc_native_setpayloadsigl(long double *x,
                                               long double  payload) {
    return __cccc_c23_setpayloadl(x, payload, 0);
}

#else
#error "unsupported long double format"
#endif

static inline long __cccc_native_llogbl(long double x) {
    return __cccc_native_llogb((double)x);
}
