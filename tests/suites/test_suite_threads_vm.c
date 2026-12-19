// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: handle checks and -fthread-safety belong to the VM; a host pthread_join of a joined thread is undefined
// Suite: the VM's <threads.h> turns bad handles away and checks lock use under
// -fthread-safety.

#include <cccc/testing.h>
#include <threads.h>

#pragma cccc suite begin "threads_vm"

static int echo(void *arg) {
    return (int)(long)arg;
}

[[cccc::test(return = 42)]]
int test_thrd_join_twice_is_an_error(void) {
    thrd_t t;
    int    res = -1;
    if (thrd_create(&t, echo, (void *)7) != thrd_success)
        return 1;
    if (thrd_join(t, &res) != thrd_success || res != 7)
        return 2;
    return thrd_join(t, &res) == thrd_error ? 42 : 3;
}

[[cccc::test(return = 42)]]
int test_thrd_detach_bad_handles_are_errors(void) {
    thrd_t t;
    if (thrd_create(&t, echo, 0) != thrd_success)
        return 1;
    if (thrd_detach(t) != thrd_success)
        return 2;
    if (thrd_detach(t) != thrd_error || thrd_join(t, 0) != thrd_error)
        return 3;
    return thrd_detach((thrd_t)0x1234) == thrd_error ? 42 : 4;
}

[[cccc::test(return = 42, flags = "-fthread-safety", reject_stderr = "DEADLOCK")]]
int test_recursive_relock_is_not_a_double_lock(void) {
    mtx_t m;
    mtx_init(&m, mtx_recursive);
    mtx_lock(&m);
    mtx_lock(&m);
    mtx_lock(&m);
    mtx_unlock(&m);
    mtx_unlock(&m);
    mtx_unlock(&m);
    mtx_destroy(&m);
    return 42;
}

[[cccc::test(return = 42, flags = "-fthread-safety", reject_stderr = "LOCK ORDER")]]
int test_destroy_forgets_lock_order(void) {
    static mtx_t a, b;
    mtx_init(&a, mtx_plain);
    mtx_init(&b, mtx_plain);
    mtx_lock(&a);
    mtx_lock(&b);
    mtx_unlock(&b);
    mtx_unlock(&a);
    mtx_destroy(&a);
    mtx_destroy(&b);
    mtx_init(&a, mtx_plain);
    mtx_init(&b, mtx_plain);
    mtx_lock(&b);
    mtx_lock(&a);
    mtx_unlock(&a);
    mtx_unlock(&b);
    mtx_destroy(&a);
    mtx_destroy(&b);
    return 42;
}

static volatile int ticks;

static int ticker(void *arg) {
    struct timespec ms = {0, 1000000};
    for (;;) {
        ticks++;
        thrd_sleep(&ms, 0);
    }
}

[[cccc::test(return = 42)]]
int test_a_passing_test_leaves_a_detached_thread_running(void) {
    thrd_t t;
    if (thrd_create(&t, ticker, 0) != thrd_success || thrd_detach(t) != thrd_success)
        return 1;
    struct timespec ms = {0, 5000000};
    thrd_sleep(&ms, 0);
    return 42;
}

[[cccc::test(return = 42)]]
int test_threads_do_not_outlive_their_test(void) {
    struct timespec ms = {0, 30000000};
    thrd_sleep(&ms, 0);
    return ticks == 0 ? 42 : 1;
}

#pragma cccc suite end
