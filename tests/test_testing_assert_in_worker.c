// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^not ok 1 - worker_asserts
// CCCC_EXPECT_STDERR: worker said no
// CCCC_EXPECT_STDERR: tss destructor ran
// CCCC_EXPECT_STDERR: ^ok 2 - after
// An Assert in a worker thread fails the test and ends the worker normally
// (its TSS destructors run); later tests still run.
#include <cccc/testing.h>
#include <stdio.h>
#include <threads.h>

static tss_t key;

static void destructor(void *p) {
    puts("tss destructor ran");
}

static int worker(void *arg) {
    tss_set(key, (void *)1);
    AssertMsg(0, "worker said no");
    return 0;
}

[[cccc::test]]
void worker_asserts(void) {
    thrd_t t;
    tss_create(&key, destructor);
    thrd_create(&t, worker, 0);
    thrd_join(t, 0);
}

[[cccc::test]]
void after(void) {
    Assert(1);
}
