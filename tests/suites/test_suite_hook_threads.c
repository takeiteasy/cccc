// CCCC_NATIVE_SKIP: the threads outlive every test, a race on real host threads
// CCCC_LEAKS_SKIP: the threads still run at exit and keep their records
// Threads a once hook starts run beside every test, on their own stacks.
#include <cccc/testing.h>
#include <threads.h>

static volatile int ticks;
static _Thread_local int mine = 5;

static int worker(void *arg) {
    volatile int local[64];
    for (int i = 0; i < 64; i++)
        local[i] = 77;
    mine = 6;
    for (;;) {
        thrd_yield();
        ticks++;
        for (int i = 0; i < 64; i++)
            Assert(local[i] == 77);
        Assert(mine == 6);
    }
}

[[cccc::test_setup(name = "beside_*", once)]]
void start_workers(void) {
    for (int i = 0; i < 4; i++) {
        thrd_t t;
        thrd_create(&t, worker, 0);
        thrd_detach(t);
    }
}

static int deep(int n) {
    volatile int fill[32];
    for (int i = 0; i < 32; i++)
        fill[i] = n;
    return n ? deep(n - 1) + fill[5] - n : 0;
}

#define TEST(n)                               \
    [[cccc::test]]                            \
    void beside_##n(void) {                   \
        int before = ticks;                   \
        struct timespec ms = {0, 2000000};    \
        for (int i = 0; i < 1000; i++) {      \
            thrd_sleep(&ms, 0);               \
            if (ticks != before)              \
                break;                        \
        }                                     \
        Assert(ticks != before);              \
        Assert(mine == 5);                    \
        Assert(deep(60) == 0);                \
    }
TEST(1) TEST(2) TEST(3) TEST(4) TEST(5) TEST(6) TEST(7) TEST(8)
