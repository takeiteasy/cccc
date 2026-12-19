// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^not ok 1 - fails
// CCCC_EXPECT_STDERR: ^ok 2 - after
// A worker released to spin as its test fails is stopped: it neither holds
// the GIL against later tests nor keeps running during them.
#include <cccc/testing.h>
#include <threads.h>
#include <time.h>

static mtx_t           mu;
static cnd_t           cv;
static int             go;
static volatile long   counter;

static void ms(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000000L}, 0);
}

static int spin(void *arg) {
    mtx_lock(&mu);
    while (!go)
        cnd_wait(&cv, &mu);
    mtx_unlock(&mu);
    for (;;)
        counter++;
    return 0;
}

[[cccc::test]]
void fails(void) {
    thrd_t t;
    mtx_init(&mu, mtx_plain);
    cnd_init(&cv);
    thrd_create(&t, spin, 0);
    ms(20);
    mtx_lock(&mu);
    go = 1;
    cnd_signal(&cv);
    mtx_unlock(&mu);
    Assert(0);
}

[[cccc::test]]
void after(void) {
    long before = counter;
    ms(50);
    Assert(counter == before);
}
