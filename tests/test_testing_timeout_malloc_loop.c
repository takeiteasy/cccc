// CCCC_NATIVE_SKIP: --testing=native refuses --test-timeout
// CCCC_FLAGS: --testing --test-timeout=1
// CCCC_EXPECT_STDERR: ^not ok 1 - spins # TIMEOUT
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A test timing out in a loop of host stdio calls (which allocate and take
// stdio locks) stops between instructions, so the next test still uses stdio.
#include <cccc/testing.h>
#include <assert.h>
#include <stdio.h>

[[cccc::test]]
void spins(void) {
    for (;;) {
        FILE *f = fopen("/dev/null", "w");
        fputs("x", f);
        fclose(f);
    }
}

[[cccc::test]]
void after(void) {
    FILE *f = fopen("/dev/null", "w");
    assert(f);
    assert(fputs("x", f) >= 0);
    assert(fclose(f) == 0);
}
