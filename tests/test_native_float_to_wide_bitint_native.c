// A float converted to a _BitInt of more than 128 bits: the nearest value that
// fits, 0 for NaN, at run time and in constants. Native only, as the type is.
// CCCC_VM_SKIP: the VM has no _BitInt wider than 128 bits
#include <complex.h>
#include <fenv.h>

typedef _BitInt(200)          S;
typedef unsigned _BitInt(200) U;

static S a = 1e30, b = -5.0, c = (S)-1e30;
static U u = 1e30, zero = -5.0;

int main(void) {
    volatile double d = 1e30, big = 1e300, five = -5.9, half = -0.5;
    volatile double nan = __builtin_nan(""), low = -0x1p199;
    if (a != (S)d || b != -5 || c != (S)-d || u != (U)d || zero != 0)
        return 1;
    U all = ~(U)0;
    S max = (S)(all >> 1), min = -max - 1;
    if ((S)big != max || (S)-big != min || (U)big != all || (U)-big != 0)
        return 2;
    if ((S)nan != 0 || (S)five != -5 || (U)five != 0)
        return 3;
    volatile _Float16        h = -5;
    volatile double _Complex z = CMPLX(1e30, 2.0);
    if ((U)h != 0 || (S)h != -5 || (S)z != a)
        return 4;
    feclearexcept(FE_ALL_EXCEPT);
    if ((U)half != 0 || (S)low != min || fetestexcept(FE_INVALID))
        return 5;
    if ((S)big != max || !fetestexcept(FE_INVALID))
        return 6;
    if ((_BitInt(2048))big <= 0)
        return 7;
    return 42;
}
