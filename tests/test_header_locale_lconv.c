// struct lconv has the C99 int_* members, in the host's order.
#include <limits.h>
#include <locale.h>
#include <string.h>

int main(void) {
    struct lconv *lc = localeconv();
    if (!lc || strcmp(lc->decimal_point, ".") != 0)
        return 1;
    if (lc->int_frac_digits != CHAR_MAX || lc->int_p_cs_precedes != CHAR_MAX ||
        lc->int_n_cs_precedes != CHAR_MAX || lc->int_p_sep_by_space != CHAR_MAX ||
        lc->int_n_sep_by_space != CHAR_MAX || lc->int_p_sign_posn != CHAR_MAX ||
        lc->int_n_sign_posn != CHAR_MAX)
        return 2;
    return 42;
}
