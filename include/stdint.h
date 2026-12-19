/* stdint.h - integer types and limits for CCCC C compiler */

#ifndef __STDINT_H
#define __STDINT_H

/* Each spelling follows the host's <stdint.h>, so a struct reached through the
 * system headers and through here is one type. */

typedef signed char   int8_t;
typedef short         int16_t;
typedef int           int32_t;
typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int  uint32_t;
#ifdef __APPLE__
typedef long long          int64_t;
typedef unsigned long long uint64_t;
#else
typedef long          int64_t;
typedef unsigned long uint64_t;
#endif

typedef int8_t   int_least8_t;
typedef int16_t  int_least16_t;
typedef int32_t  int_least32_t;
typedef int64_t  int_least64_t;
typedef uint8_t  uint_least8_t;
typedef uint16_t uint_least16_t;
typedef uint32_t uint_least32_t;
typedef uint64_t uint_least64_t;

#ifdef __APPLE__
typedef int8_t   int_fast8_t;
typedef int16_t  int_fast16_t;
typedef int32_t  int_fast32_t;
typedef int64_t  int_fast64_t;
typedef uint8_t  uint_fast8_t;
typedef uint16_t uint_fast16_t;
typedef uint32_t uint_fast32_t;
typedef uint64_t uint_fast64_t;
#else
typedef signed char   int_fast8_t;
typedef long          int_fast16_t;
typedef long          int_fast32_t;
typedef long          int_fast64_t;
typedef unsigned char uint_fast8_t;
typedef unsigned long uint_fast16_t;
typedef unsigned long uint_fast32_t;
typedef unsigned long uint_fast64_t;
#endif

typedef long          intptr_t;
typedef unsigned long uintptr_t;
typedef long          intmax_t;
typedef unsigned long uintmax_t;

#define INT8_MIN  (-128)
#define INT8_MAX  127
#define INT16_MIN (-32768)
#define INT16_MAX 32767
#define INT32_MIN (-2147483647 - 1)
#define INT32_MAX 2147483647
#define UINT8_MAX  255
#define UINT16_MAX 65535
#define UINT32_MAX 4294967295U
#ifdef __APPLE__
#define INT64_MIN  (-9223372036854775807LL - 1)
#define INT64_MAX  9223372036854775807LL
#define UINT64_MAX 18446744073709551615ULL
#else
#define INT64_MIN  (-9223372036854775807L - 1)
#define INT64_MAX  9223372036854775807L
#define UINT64_MAX 18446744073709551615UL
#endif

#define INT_LEAST8_MIN   INT8_MIN
#define INT_LEAST8_MAX   INT8_MAX
#define INT_LEAST16_MIN  INT16_MIN
#define INT_LEAST16_MAX  INT16_MAX
#define INT_LEAST32_MIN  INT32_MIN
#define INT_LEAST32_MAX  INT32_MAX
#define INT_LEAST64_MIN  INT64_MIN
#define INT_LEAST64_MAX  INT64_MAX
#define UINT_LEAST8_MAX  UINT8_MAX
#define UINT_LEAST16_MAX UINT16_MAX
#define UINT_LEAST32_MAX UINT32_MAX
#define UINT_LEAST64_MAX UINT64_MAX

#define INT_FAST8_MIN   INT8_MIN
#define INT_FAST8_MAX   INT8_MAX
#define UINT_FAST8_MAX  UINT8_MAX
#define INT_FAST64_MIN  INT64_MIN
#define INT_FAST64_MAX  INT64_MAX
#define UINT_FAST64_MAX UINT64_MAX
#ifdef __APPLE__
#define INT_FAST16_MIN  INT16_MIN
#define INT_FAST16_MAX  INT16_MAX
#define UINT_FAST16_MAX UINT16_MAX
#define INT_FAST32_MIN  INT32_MIN
#define INT_FAST32_MAX  INT32_MAX
#define UINT_FAST32_MAX UINT32_MAX
#else
#define INT_FAST16_MIN  INT64_MIN
#define INT_FAST16_MAX  INT64_MAX
#define UINT_FAST16_MAX UINT64_MAX
#define INT_FAST32_MIN  INT64_MIN
#define INT_FAST32_MAX  INT64_MAX
#define UINT_FAST32_MAX UINT64_MAX
#endif

#define INTPTR_MIN  (-9223372036854775807L - 1)
#define INTPTR_MAX  9223372036854775807L
#define UINTPTR_MAX 18446744073709551615UL
#define INTMAX_MIN  (-9223372036854775807L - 1)
#define INTMAX_MAX  9223372036854775807L
#define UINTMAX_MAX 18446744073709551615UL

/* size_t and ptrdiff_t are `unsigned long` and `long` (include/stddef.h). */
#define PTRDIFF_MIN (-9223372036854775807L - 1)
#define PTRDIFF_MAX 9223372036854775807L
#define SIZE_MAX    18446744073709551615UL

/* sig_atomic_t is `int` (include/signal.h). */
#define SIG_ATOMIC_MIN (-2147483647 - 1)
#define SIG_ATOMIC_MAX 2147483647

/* wchar_t is unsigned on Linux aarch64 and signed elsewhere; wint_t is
 * `unsigned int`. */
#if defined(__linux__) && defined(__aarch64__)
#define WCHAR_MIN 0
#define WCHAR_MAX 4294967295U
#else
#define WCHAR_MIN (-2147483647 - 1)
#define WCHAR_MAX 2147483647
#endif
#define WINT_MIN 0U
#define WINT_MAX 4294967295U

/* Widths in bits (C23). */
#define INT8_WIDTH          8
#define UINT8_WIDTH         8
#define INT16_WIDTH         16
#define UINT16_WIDTH        16
#define INT32_WIDTH         32
#define UINT32_WIDTH        32
#define INT64_WIDTH         64
#define UINT64_WIDTH        64
#define INT_LEAST8_WIDTH    8
#define UINT_LEAST8_WIDTH   8
#define INT_LEAST16_WIDTH   16
#define UINT_LEAST16_WIDTH  16
#define INT_LEAST32_WIDTH   32
#define UINT_LEAST32_WIDTH  32
#define INT_LEAST64_WIDTH   64
#define UINT_LEAST64_WIDTH  64
#define INT_FAST8_WIDTH     8
#define UINT_FAST8_WIDTH    8
#define INT_FAST64_WIDTH    64
#define UINT_FAST64_WIDTH   64
#ifdef __APPLE__
#define INT_FAST16_WIDTH    16
#define UINT_FAST16_WIDTH   16
#define INT_FAST32_WIDTH    32
#define UINT_FAST32_WIDTH   32
#else
#define INT_FAST16_WIDTH    64
#define UINT_FAST16_WIDTH   64
#define INT_FAST32_WIDTH    64
#define UINT_FAST32_WIDTH   64
#endif
#define INTPTR_WIDTH        64
#define UINTPTR_WIDTH       64
#define INTMAX_WIDTH        64
#define UINTMAX_WIDTH       64
#define PTRDIFF_WIDTH       64
#define SIZE_WIDTH          64
#define SIG_ATOMIC_WIDTH    32
#define WCHAR_WIDTH         32
#define WINT_WIDTH          32

/* Constant macros: the suffix gives the type of the matching typedef. */
#define INT8_C(x)    x
#define INT16_C(x)   x
#define INT32_C(x)   x
#define UINT8_C(x)   x
#define UINT16_C(x)  x
#define UINT32_C(x)  x##U
#ifdef __APPLE__
#define INT64_C(x)   x##LL
#define UINT64_C(x)  x##ULL
#else
#define INT64_C(x)   x##L
#define UINT64_C(x)  x##UL
#endif
#define INTMAX_C(x)  x##L
#define UINTMAX_C(x) x##UL

#endif /* __STDINT_H */
