// The <math.h> classification macros and their builtins.
#include <float.h>
#include <math.h>

static int calls;
static double next(void) {
    calls++;
    return 1.0;
}

int main(void) {
    double nan_val = 0.0 / 0.0; // default quiet NaN, zero payload

    if (!isnan(nan_val))
        return 1;
    if (isnan(1.0))
        return 2;
    if (isnan(0.0))
        return 3;

    if (!isinf(INFINITY))
        return 4;
    if (isinf(1.0))
        return 5;
    if (isinf(nan_val))
        return 6; // the original bug: this used to misclassify as Inf

    // signbit: correct for -0.0 and NaN, unlike the old `x < 0` formula.
    if (signbit(0.0))
        return 7;
    if (!signbit(-0.0))
        return 8;
    if (signbit(5.0))
        return 9;
    if (!signbit(-5.0))
        return 10;

    // fpclassify: FP_ZERO for 0.0 (the old formula could never produce
    // this), FP_NAN for NaN (not FP_INFINITE, the original bug),
    // FP_SUBNORMAL for a subnormal, FP_NORMAL/FP_INFINITE otherwise.
    if (fpclassify(0.0) != FP_ZERO)
        return 11;
    if (fpclassify(1.0) != FP_NORMAL)
        return 12;
    if (fpclassify(nan_val) != FP_NAN)
        return 13;
    if (fpclassify(INFINITY) != FP_INFINITE)
        return 14;
    double subnorm = DBL_TRUE_MIN;
    if (fpclassify(subnorm) != FP_SUBNORMAL)
        return 15;

    // isnormal: false for subnormals (the old formula only excluded
    // NaN/Inf/zero, not the subnormal range).
    if (isnormal(subnorm))
        return 16;
    if (!isnormal(1.0))
        return 17;
    if (isnormal(0.0))
        return 18;

    if (!isfinite(1.0))
        return 19;
    if (isfinite(INFINITY))
        return 20;
    if (isfinite(nan_val))
        return 21;

    // float variants.
    float fnan = (float)nan_val;
    if (!isnan(fnan))
        return 22;
    if (!signbit(-5.0f))
        return 23;
    if (fpclassify(0.0f) != FP_ZERO)
        return 24;

    // A float subnormal is a normal double.
    volatile float fsub = 1e-40f;
    if (fpclassify(fsub) != FP_SUBNORMAL)
        return 25;
    if (!__builtin_signbit(-0.0))
        return 26;

    // The argument is evaluated once.
    if (!isfinite(next()) || !isnormal(next()) || isnan(next()) || calls != 3)
        return 27;

    // Codes other than <math.h>'s own.
    if (__builtin_fpclassify(10, 11, 12, 13, 14, next()) != 12 || calls != 4)
        return 28;
    if (__builtin_fpclassify(10, 11, 12, 13, 14, 0.0) != 14)
        return 29;

    // The macros take an integer.
    int one = 1;
    if (isnan(one) || isinf(one) || signbit(one) || !isfinite(1) ||
        !isnormal(one) || fpclassify(0) != FP_ZERO)
        return 31;
    volatile long double wide = -1.0L;
    if (!signbit(wide) || !isnormal(wide) || isnan(wide) || isinf(wide))
        return 32;

    // Constants fold.
    static_assert(__builtin_isinf(__builtin_inf()));
    static int constant = isnan(1.0);
    if (constant)
        return 30;

    return 42;
}
