// CCCC_NATIVE_SKIP: --testing=native refuses --test-timeout
// CCCC_FLAGS: --testing --test-timeout=1
// CCCC_EXPECT_STDERR: ^not ok 1 - blocked # TIMEOUT
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A test blocked in a host call that never returns to the VM times out after
// a short grace period, and the next test still runs.
#include <cccc/testing.h>
#include <assert.h>
#include <stdlib.h>

[[cccc::test]]
void blocked(void) {
    system("sleep 3");
}

[[cccc::test]]
void after(void) {
    assert(1 + 1 == 2);
}
