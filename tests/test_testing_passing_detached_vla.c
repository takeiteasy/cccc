// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_EXPECT_STDERR: ^ok 1 - spawns
// CCCC_EXPECT_STDERR: ^ok 2 - vla_while_worker_ends
// CCCC_EXPECT_STDERR: ^ok 3 - vla_after_worker_ends
// A worker that ends while later tests run VLA code does not unbalance the
// heap-reclaim marks.
#include <cccc/testing.h>
#include <threads.h>
#include <time.h>

static void us(long n) {
    thrd_sleep(&(struct timespec){0, n * 1000L}, 0);
}

static int worker(void *arg) {
    us(30000);
    return 0;
}

static int sum_vla(int n) {
    int v[n];
    if (n == 32)
        us(100);
    for (int i = 0; i < n; i++)
        v[i] = i;
    int s = 0;
    for (int i = 0; i < n; i++)
        s += v[i];
    return s;
}

[[cccc::test]]
void spawns(void) {
    thrd_t t;
    thrd_create(&t, worker, 0);
    thrd_detach(t);
}

[[cccc::test]]
void vla_while_worker_ends(void) {
    for (int i = 0; i < 400; i++) {
        Assert(sum_vla(32) == 496);
        us(200);
    }
}

[[cccc::test]]
void vla_after_worker_ends(void) {
    us(60000);
    for (int i = 0; i < 100; i++)
        Assert(sum_vla(8) == 28);
}
