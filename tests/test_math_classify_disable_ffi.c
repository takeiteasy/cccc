// CCCC_FLAGS: --disable-ffi
// CCCC_NATIVE_SKIP: VM FFI policy
// CCCC_REJECT_STDOUT: FFI SAFETY ERROR

#include <math.h>

int main(void) {
    volatile double      d = 1;
    volatile float       f = -1;
    volatile long double l = 0;
    return !isnan(d) && signbit(f) && fpclassify(l) == FP_ZERO &&
                   !__builtin_isinf(d) && !issignaling(d) && iseqsig(d, 1.0)
               ? 42
               : 1;
}
