// CCCC_NATIVE_SKIP: negative tests are VM-only
// CCCC_FLAGS: --testing -Wall -Wno-unused
#include <cccc/testing.h>
#include <limits.h>

#pragma cccc suite begin "div_by_zero_constant"

[[cccc::test(error = "division by zero in constant expression")]]
void enumerator(void) {
    enum { A = 1 / 0 };
}

[[cccc::test(error = "division by zero in constant expression")]]
void case_label(void) {
    switch (1) {
        case 1 % 0: break;
    }
}

[[cccc::test(error = "division by zero in constant expression")]]
void static_assertion(void) {
    _Static_assert(1 / 0 == 0);
}

[[cccc::test(error = "division by zero in constant expression")]]
void static_initializer(void) {
    static int x = 1 / 0;
}

[[cccc::test(error = "division by zero in constant expression")]]
void bit_field_width(void) {
    struct {
        int b : 1 / 0;
    } s;
}

[[cccc::test(error = "constexpr initializer is not a constant expression")]]
void constexpr_initializer(void) {
    constexpr int x = 1 / 0;
}

// The compiler must not run this division itself: it traps on x86.
[[cccc::test]] void smallest_by_minus_one(void) {
    _Static_assert(LLONG_MIN / -1 == LLONG_MIN);
    _Static_assert(LLONG_MIN % -1 == 0);
}

#pragma cccc suite end
