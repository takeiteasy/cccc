// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^not ok 1 - fails
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A worker asleep when its test fails ends on waking; it never writes into a
// later test's state.
#include <cccc/testing.h>
#include <threads.h>
#include <time.h>

static volatile int woke;

static void ms(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000000L}, 0);
}

static int sleeper(void *arg) {
    ms(200);
    woke = 1;
    return 0;
}

[[cccc::test]]
void fails(void) {
    thrd_t t;
    thrd_create(&t, sleeper, 0);
    ms(20);
    Assert(0);
}

[[cccc::test]]
void after(void) {
    ms(400);
    Assert(!woke);
}
