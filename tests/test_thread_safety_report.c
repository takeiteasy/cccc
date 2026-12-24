// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// CCCC_FLAGS: -fthread-safety
// A report names both lines and threads, and one pair of lines is reported
// once however many addresses it races on.
// CCCC_EXPECT_STDERR: DATA RACE DETECTED ======
// CCCC_EXPECT_STDERR: ^write at .*_report\.c:22 by thread 1$
// CCCC_EXPECT_STDERR: ^read at .*_report\.c:31 by main$
// CCCC_EXPECT_STDERR: MIXED ATOMIC/NON-ATOMIC ACCESS DETECTED ======
// CCCC_EXPECT_STDERR: ^atomic write at .*_report\.c:23 by thread 1$
// CCCC_EXPECT_STDERR: ^read at .*_report\.c:32 by main$
// CCCC_REJECT_STDERR: DATA RACE([[:space:]]|.)*DATA RACE
#include <stdatomic.h>
#include <threads.h>

static int         a[1000];
static _Atomic int n;
static _Atomic int ready;

static int fill(void *arg) {
    (void)arg;
    for (int i = 0; i < 1000; i++)
        a[i] = 1;
    n = 1;
    atomic_store_explicit(&ready, 1, memory_order_relaxed);
    return 0;
}

static int sum(void) {
    int s = 0;
    for (int i = 0; i < 1000; i++)
        s += a[i];
    return s + *(int *)&n;
}

int main(void) {
    thrd_t t;
    thrd_create(&t, fill, 0);
    while (!atomic_load_explicit(&ready, memory_order_relaxed))
        thrd_yield();
    int s = sum();
    thrd_join(t, 0);
    return s == 1001 ? 42 : 1;
}
