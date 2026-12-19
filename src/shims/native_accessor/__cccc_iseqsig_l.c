#include <fenv.h>
static int __cccc_iseqsig_l(long double x, long double y) {
    if (__builtin_isnan(x) || __builtin_isnan(y)) feraiseexcept(FE_INVALID);
    return x == y;
}
