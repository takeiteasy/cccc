// CCCC_NATIVE_SKIP: #pragma cccc config safety checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=overflow
// CCCC_EXPECT_STDERR: INTEGER OVERFLOW
// CLI flags win over #pragma cccc config(...): the pragma tries to
// disable overflow checks, but --safety=overflow on the CLI takes priority,
// so the overflow below is still caught.

#pragma cccc config(overflow = false)

#include "limits.h"

int main() {
    long long x      = LLONG_MAX;
    long long result = x + 1;
    return 42;
}
