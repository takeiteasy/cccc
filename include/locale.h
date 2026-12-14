/* locale.h - localization declarations for CCCC
 *
 * LC_* numbering is CCCC's own canonical numbering, not the host's -- macOS
 * and glibc disagree. wrap_setlocale (src/stdlib/locale.c) translates it to
 * the host's real values before calling the host setlocale(), and the
 * a native build shim does the same, so compiled bytecode stays portable across
 * hosts.
 */

#ifndef __LOCALE_H
#define __LOCALE_H

/* #1132 self-hosting spike: this exact file is also what a native/generated
 * re-emission's replayed `#include <locale.h>` resolves to (run_native_
 * backend forwards -I./include straight through to the host cc, and -I
 * paths are searched ahead of system directories) -- but struct lconv below
 * is CCCC's own trimmed ISO C89 subset (missing the C99+ int_p_cs_precedes/
 * int_n_cs_precedes/int_p_sep_by_space/int_n_sep_by_space/int_p_sign_posn/
 * int_n_sign_posn fields real hosts have), so a real host compiler that also
 * reaches the real system <locale.h> (as cccc's own src/cccc/build.c's transitive
 * includes do) sees two incompatible `struct lconv` definitions -- same
 * shape as #1021/#1022/#1040 (fenv.h/pthread.h/stdio.h): guard the whole
 * CCCC-flavored body and hand off to the host's own <locale.h> via
 * #include_next. __CCCC__ is defined unconditionally by CCCC's own
 * preprocessor before any header is read, so its absence here means a
 * genuine host compiler is reprocessing this file -- only possible during
 * a native build/--lowered serializer replay. */
#ifdef __CCCC__

#include "stddef.h" /* C requires <locale.h> to define NULL */

#define LC_ALL      0
#define LC_COLLATE  1
#define LC_CTYPE    2
#define LC_MONETARY 3
#define LC_NUMERIC  4
#define LC_TIME     5

struct lconv {
    char *decimal_point;
    char *thousands_sep;
    char *grouping;
    char *int_curr_symbol;
    char *currency_symbol;
    char *mon_decimal_point;
    char *mon_thousands_sep;
    char *mon_grouping;
    char *positive_sign;
    char *negative_sign;
    char  int_frac_digits;
    char  frac_digits;
    char  p_cs_precedes;
    char  p_sep_by_space;
    char  n_cs_precedes;
    char  n_sep_by_space;
    char  p_sign_posn;
    char  n_sign_posn;
};

extern char *setlocale(int category, const char *locale);
extern struct lconv *localeconv(void);

#else
#include_next <locale.h>
#endif /* __CCCC__ */

#endif /* __LOCALE_H */
