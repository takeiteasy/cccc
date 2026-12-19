// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: div-by-zero and invalid indirect-call traps are VM-only (native.md divergences)
// Consolidated suite: VM runtime traps that need no flag

#include <cccc/testing.h>
#include <stdint.h>

#pragma cccc suite begin "vm_traps"

// Integer division by zero traps and survives optimisation.
[[cccc::test(exit_code = 255)]]
void test_div_by_zero_optimized(void) {
    int result = 42 / (6 - 6);
    (void)result;
}

// Calling an invalid function pointer traps.
[[cccc::test(exit_code = 255)]]
void test_invalid_funcptr(void) {
    int (*fn)(void) = (int (*)(void))(intptr_t)12345;
    fn();
}

#pragma cccc suite end
