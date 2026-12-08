#include <fenv.h>
static int __cccc_iseqsig_f(float x, float y) {
    if (__builtin_isnan(x) || __builtin_isnan(y)) feraiseexcept(FE_INVALID);
    return x == y;
}
