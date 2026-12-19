// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^not ok 1 - fails
// CCCC_EXPECT_STDERR: ^ok 2 - after
// CCCC_REJECT_STDERR: dtor ran
// An abandoned worker skips its TSS destructors.
#include <cccc/testing.h>
#include <stdio.h>
#include <threads.h>
#include <time.h>

static tss_t key;

static void ms(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000000L}, 0);
}

static void dtor(void *p) {
    puts("dtor ran");
}

static int worker(void *arg) {
    tss_set(key, (void *)1);
    ms(100);
    return 0;
}

[[cccc::test]]
void fails(void) {
    thrd_t t;
    tss_create(&key, dtor);
    thrd_create(&t, worker, 0);
    ms(20);
    Assert(0);
}

[[cccc::test]]
void after(void) {
    ms(300);
    Assert(1);
}
