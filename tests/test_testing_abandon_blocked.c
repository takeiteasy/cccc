// CCCC_NATIVE_SKIP: --testing=native refuses --test-timeout
// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_LEAKS_SKIP: an abandoned thread still blocked at exit keeps its host stack
// CCCC_EXPECT_STDERR: ^not ok 1 - fails
// CCCC_EXPECT_STDERR: ^# test 1: 1 guest thread\(s\) still blocked
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A worker blocked for good on a condition does not hang the run; the harness
// reports it and moves on.
#include <cccc/testing.h>
#include <threads.h>
#include <time.h>

static mtx_t mu;
static cnd_t cv;

static void ms(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000000L}, 0);
}

static int waiter(void *arg) {
    mtx_lock(&mu);
    cnd_wait(&cv, &mu);
    mtx_unlock(&mu);
    return 0;
}

[[cccc::test]]
void fails(void) {
    thrd_t t;
    mtx_init(&mu, mtx_plain);
    cnd_init(&cv);
    thrd_create(&t, waiter, 0);
    ms(20);
    Assert(0);
}

[[cccc::test]]
void after(void) {
    Assert(1);
}
