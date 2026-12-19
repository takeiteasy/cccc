// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: worker failed first
// CCCC_EXPECT_STDERR: ^not ok 1 - both_fail
// CCCC_REJECT_STDERR: main failed second
// The first failing Assert's message is the one reported.
#include <cccc/testing.h>
#include <threads.h>

static int worker(void *arg) {
    AssertMsg(0, "worker failed first");
    return 0;
}

[[cccc::test]]
void both_fail(void) {
    thrd_t t;
    thrd_create(&t, worker, 0);
    thrd_join(t, 0);
    AssertMsg(0, "main failed second");
}
