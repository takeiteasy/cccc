// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: arguments the NaN builtins refuse.

#include <cccc/testing.h>
#pragma cccc suite begin "builtin_nan_errors"

[[cccc::test(error = "constant")]] void test_static(void) {
    static double d = __builtin_nan("xyz");
}
[[cccc::test(error = "__builtin_nans needs a string literal with a number")]]
void test_signaling(void) {
    const char *number = "1";
    double      d      = __builtin_nans(number);
}
[[cccc::test(error = "__builtin_nansf needs a string literal with a number")]]
void test_signaling_text(void) {
    float f = __builtin_nansf("0x");
}

#pragma cccc suite end
