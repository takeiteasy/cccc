#include <fenv.h>
static int __cccc_iseqsig_d(double x, double y) {
    if (__builtin_isnan(x) || __builtin_isnan(y)) feraiseexcept(FE_INVALID);
    return x == y;
}
