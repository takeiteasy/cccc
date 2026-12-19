// CCCC_NATIVE_SKIP: --testing=native refuses --test-timeout
// CCCC_FLAGS: --testing --test-timeout=1
// CCCC_EXPECT_STDERR: ^not ok 1 - hangs # TIMEOUT
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A test times out while a worker that never blocks holds the GIL.
#include <cccc/testing.h>
#include <threads.h>
#include <time.h>

static volatile long counter;

static void ms(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000000L}, 0);
}

static int spin(void *arg) {
    for (;;)
        counter++;
    return 0;
}

[[cccc::test]]
void hangs(void) {
    thrd_t t;
    thrd_create(&t, spin, 0);
    for (;;)
        ms(1);
}

[[cccc::test]]
void after(void) {
    long before = counter;
    ms(50);
    Assert(counter == before);
}
