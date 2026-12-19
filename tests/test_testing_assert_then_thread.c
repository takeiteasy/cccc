// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^ok 2 - threads
// CCCC_EXPECT_STDERR: ^not ok 1 - bad
// A thread can be created and joined after an earlier test failed an Assert.
#include <cccc/testing.h>
#include <threads.h>

static int worker(void *arg) {
    return (int)(long)arg;
}

[[cccc::test]]
void bad(void) {
    Assert(0);
}

[[cccc::test]]
void threads(void) {
    thrd_t t;
    int    r = 0;
    Assert(thrd_create(&t, worker, (void *)42) == thrd_success);
    thrd_join(t, &r);
    Assert(r == 42);
}
