// CCCC_NATIVE_SKIP: --testing=native refuses --test-timeout
// CCCC_FLAGS: --testing --test-timeout=1
// CCCC_EXPECT_STDERR: ^not ok 1 - hangs # TIMEOUT
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A test that times out leaves its still-running worker behind no longer.
#include <cccc/testing.h>
#include <threads.h>
#include <time.h>

static volatile long counter;

static void us1(void) {
    thrd_sleep(&(struct timespec){0, 1000000L}, 0);
}

static int loopy(void *arg) {
    for (;;) {
        counter++;
        us1();
    }
    return 0;
}

[[cccc::test]]
void hangs(void) {
    thrd_t t;
    thrd_create(&t, loopy, 0);
    for (;;)
        us1();
}

[[cccc::test]]
void after(void) {
    long before = counter;
    thrd_sleep(&(struct timespec){0, 50000000L}, 0);
    Assert(counter == before);
}
