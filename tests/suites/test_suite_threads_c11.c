// CCCC_FLAGS: --testing
// Suite: <threads.h> flag and argument handling, the same on the VM and in a
// native build.

#include <cccc/testing.h>
#include <signal.h>
#include <stdatomic.h>
#include <string.h>
#include <threads.h>
#include <time.h>

#pragma cccc suite begin "threads_c11"

static struct timespec after_ms(long ms) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    ts.tv_nsec += ms * 1000000L;
    ts.tv_sec += ts.tv_nsec / 1000000000L;
    ts.tv_nsec %= 1000000000L;
    return ts;
}

[[cccc::test(return = 42)]]
int test_mtx_recursive_with_timed_relocks(void) {
    mtx_t m;
    if (mtx_init(&m, mtx_recursive | mtx_timed) != thrd_success)
        return 1;
    if (mtx_trylock(&m) != thrd_success || mtx_trylock(&m) != thrd_success)
        return 2;
    mtx_unlock(&m);
    mtx_unlock(&m);
    mtx_destroy(&m);

    if (mtx_init(&m, mtx_plain) != thrd_success)
        return 3;
    if (mtx_trylock(&m) != thrd_success || mtx_trylock(&m) != thrd_busy)
        return 4;
    mtx_unlock(&m);
    mtx_destroy(&m);
    return 42;
}

[[cccc::test(return = 42)]]
int test_mtx_init_ignores_old_contents(void) {
    mtx_t m;
    cnd_t c;
    memset(&m, 0xff, sizeof m);
    memset(&c, 0xff, sizeof c);
    if (mtx_init(&m, mtx_plain) != thrd_success || mtx_lock(&m) != thrd_success)
        return 1;
    mtx_unlock(&m);
    mtx_destroy(&m);
    if (cnd_init(&c) != thrd_success || cnd_signal(&c) != thrd_success)
        return 2;
    cnd_destroy(&c);
    return 42;
}

[[cccc::test(return = 42)]]
int test_mtx_init_rejects_bad_type(void) {
    mtx_t m;
    if (mtx_init(&m, 4) != thrd_error || mtx_init(&m, -1) != thrd_error)
        return 1;
    return 42;
}

[[cccc::test(return = 42)]]
int test_mtx_timedlock_needs_mtx_timed(void) {
    mtx_t           m;
    struct timespec ts = after_ms(50);
    if (mtx_init(&m, mtx_plain) != thrd_success)
        return 1;
    if (mtx_timedlock(&m, &ts) != thrd_error)
        return 2;
    mtx_destroy(&m);
    return 42;
}

static mtx_t      held;
static atomic_int held_ready;
static atomic_int held_release;

static int holder(void *arg) {
    (void)arg;
    mtx_lock(&held);
    atomic_store(&held_ready, 1);
    while (!atomic_load(&held_release))
        thrd_yield();
    mtx_unlock(&held);
    return 0;
}

[[cccc::test(return = 42)]]
int test_mtx_timedlock_times_out(void) {
    atomic_store(&held_ready, 0);
    atomic_store(&held_release, 0);
    if (mtx_init(&held, mtx_timed) != thrd_success)
        return 1;
    thrd_t t;
    if (thrd_create(&t, holder, 0) != thrd_success)
        return 2;
    while (!atomic_load(&held_ready))
        thrd_yield();
    struct timespec ts = after_ms(20);
    int             rc = mtx_timedlock(&held, &ts);
    atomic_store(&held_release, 1);
    thrd_join(t, 0);
    mtx_destroy(&held);
    return rc == thrd_timedout ? 42 : 3;
}

static once_flag  once = ONCE_FLAG_INIT;
static atomic_int once_entered;
static atomic_int once_finished;

static void slow_init(void) {
    atomic_store(&once_entered, 1);
    thrd_sleep(&(struct timespec){.tv_nsec = 50000000}, 0);
    atomic_store(&once_finished, 1);
}

static void other_init(void) {}

static int once_runner(void *arg) {
    (void)arg;
    call_once(&once, slow_init);
    return 0;
}

[[cccc::test(return = 42)]]
int test_call_once_waits_for_the_running_call(void) {
    once = ONCE_FLAG_INIT;
    atomic_store(&once_entered, 0);
    atomic_store(&once_finished, 0);
    thrd_t t;
    if (thrd_create(&t, once_runner, 0) != thrd_success)
        return 1;
    while (!atomic_load(&once_entered))
        thrd_yield();
    call_once(&once, other_init);
    int finished = atomic_load(&once_finished);
    thrd_join(t, 0);
    return finished ? 42 : 2;
}

static atomic_int sig_calls;
static atomic_int sig_inside;
static atomic_int sig_release;

static void on_usr1(int sig) {
    (void)sig;
    if (atomic_fetch_add(&sig_calls, 1) == 0) {
        atomic_store(&sig_inside, 1);
        while (!atomic_load(&sig_release))
            thrd_yield();
    }
}

static int raiser(void *arg) {
    (void)arg;
    raise(SIGTERM);
    return 0;
}

// A handler blocks its own signal for the thread it runs on, not for the
// others.
[[cccc::test(return = 42)]]
int test_signal_block_is_per_thread(void) {
    atomic_store(&sig_calls, 0);
    atomic_store(&sig_inside, 0);
    atomic_store(&sig_release, 0);
    if (signal(SIGTERM, on_usr1) == SIG_ERR)
        return 1;
    thrd_t t;
    if (thrd_create(&t, raiser, 0) != thrd_success)
        return 2;
    while (!atomic_load(&sig_inside))
        thrd_yield();
    raise(SIGTERM);
    int calls = atomic_load(&sig_calls);
    atomic_store(&sig_release, 1);
    thrd_join(t, 0);
    signal(SIGTERM, SIG_DFL);
    return calls == 2 ? 42 : 3;
}

#pragma cccc suite end
