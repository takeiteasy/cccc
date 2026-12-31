// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: misuse of the __builtin_va_* names.

#include <cccc/testing.h>
#pragma cccc suite begin "va_builtin_errors"

[[cccc::test(error = "'__builtin_va_arg' needs a va_list")]]
void test_arg(void) {
    int x = 0;
    __builtin_va_arg(x, int);
}
[[cccc::test(error = "'__builtin_va_copy' needs a va_list")]]
void test_copy(void) {
    __builtin_va_list a;
    int               b = 0;
    __builtin_va_copy(a, b);
}
[[cccc::test(error = "'__builtin_va_end' needs a va_list")]]
void test_end(void) {
    __builtin_va_end(1);
}

#pragma cccc suite end
