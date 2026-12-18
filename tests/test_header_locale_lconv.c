// struct lconv has the C99 int_* members; the C locale values of the other
// members are the same on every host.
#include <limits.h>
#include <locale.h>
#include <string.h>

int main(void) {
    struct lconv *lc = localeconv();
    if (!lc || strcmp(lc->decimal_point, ".") != 0)
        return 1;
    if (lc->int_frac_digits != CHAR_MAX || lc->frac_digits != CHAR_MAX)
        return 2;
    char sum = lc->int_p_cs_precedes + lc->int_n_cs_precedes + lc->int_p_sep_by_space +
               lc->int_n_sep_by_space + lc->int_p_sign_posn + lc->int_n_sign_posn;
    (void)sum;
    return 42;
}
