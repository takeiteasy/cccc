// CCCC_NATIVE_SKIP: --testing=native refuses --test-timeout
// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^ok 1 - starts
// CCCC_EXPECT_STDERR: ^ok 2 - waits
// CCCC_REJECT_STDOUT: ^worker finished
// CCCC_REJECT_STDERR: ^worker finished
// A worker left running by a passing test is stopped when the test returns.
#include <cccc/testing.h>
#include <stdio.h>
#include <threads.h>
#include <time.h>

static void ms(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000000L}, 0);
}

static int worker(void *arg) {
    ms(100);
    puts("worker finished");
    return 0;
}

[[cccc::test]]
void starts(void) {
    thrd_t t;
    thrd_create(&t, worker, 0);
}

[[cccc::test]]
void waits(void) {
    ms(300);
}
