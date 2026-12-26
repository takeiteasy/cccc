// pthread_cancel, its cancellation points and cleanup handlers.
#include <cccc/testing.h>
#include <errno.h>
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  cond = PTHREAD_COND_INITIALIZER;
static char            log_text[32];
static _Atomic int       ready, reached;

static void note(void *text) { strcat(log_text, text); }
static void unlock(void *m) {
    note("u");
    pthread_mutex_unlock(m);
}

static void nap(long ms) { nanosleep(&(struct timespec){ms / 1000, ms % 1000 * 1000000}, NULL); }

// Starts `f`, cancels it once it is ready, and returns whether it was
// cancelled within a second.
static int cancelled(void *(*f)(void *)) {
    pthread_t       t;
    void           *result;
    struct timespec a, b;
    ready = reached = 0;
    log_text[0]     = 0;
    pthread_create(&t, NULL, f, NULL);
    while (!ready)
        nap(1);
    nap(5);
    clock_gettime(CLOCK_MONOTONIC, &a);
    if (pthread_cancel(t) || pthread_join(t, &result))
        return 0;
    clock_gettime(CLOCK_MONOTONIC, &b);
    return result == PTHREAD_CANCELED && !reached && b.tv_sec - a.tv_sec <= 1;
}

static void *wait_forever(void *arg) {
    pthread_mutex_lock(&lock);
    pthread_cleanup_push(unlock, &lock);
    ready = 1;
    for (;;)
        pthread_cond_wait(&cond, &lock);
    pthread_cleanup_pop(1);
    reached = 1;
    return NULL;
}

[[cccc::test(return = 42)]] int a_condition_wait(void) {
    if (!cancelled(wait_forever) || strcmp(log_text, "u"))
        return 1;
    // The handler had the mutex, and gave it back.
    int rc = pthread_mutex_trylock(&lock);
    pthread_mutex_unlock(&lock);
    return rc == 0 ? 42 : 2;
}

static void *wait_long(void *arg) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += 30;
    pthread_mutex_lock(&lock);
    pthread_cleanup_push(unlock, &lock);
    ready = 1;
    while (pthread_cond_timedwait(&cond, &lock, &t) == 0)
        ;
    pthread_cleanup_pop(1);
    reached = 1;
    return NULL;
}
[[cccc::test(return = 42)]] int a_timed_wait(void) { return cancelled(wait_long) ? 42 : 1; }

[[cccc::test(return = 42)]] int a_timed_wait_still_times_out(void) {
    struct timespec a, b;
    clock_gettime(CLOCK_REALTIME, &a);
    a.tv_nsec += 70000000;
    if (a.tv_nsec >= 1000000000) {
        a.tv_nsec -= 1000000000;
        a.tv_sec++;
    }
    pthread_mutex_lock(&lock);
    int rc;
    while ((rc = pthread_cond_timedwait(&cond, &lock, &a)) == 0)
        ;
    pthread_mutex_unlock(&lock);
    clock_gettime(CLOCK_REALTIME, &b);
    return rc == ETIMEDOUT && (b.tv_sec > a.tv_sec || b.tv_nsec >= a.tv_nsec) ? 42 : 1;
}

static void *sleep_long(void *arg) {
    ready = 1;
    sleep(30);
    reached = 1;
    return NULL;
}
static void *nanosleep_long(void *arg) {
    ready = 1;
    nap(30000);
    reached = 1;
    return NULL;
}
static void *usleep_often(void *arg) {
    ready = 1;
    for (int i = 0; i < 300; i++)
        usleep(100000);
    reached = 1;
    return NULL;
}
[[cccc::test(return = 42)]] int sleeps(void) {
    return cancelled(sleep_long) && cancelled(nanosleep_long) && cancelled(usleep_often) ? 42 : 1;
}

[[cccc::test(return = 42)]] int a_sleep_keeps_its_length(void) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    nap(75);
    clock_gettime(CLOCK_MONOTONIC, &b);
    long ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
    return ms >= 74 && sleep(0) == 0 ? 42 : 1;
}

static void *test_often(void *arg) {
    ready = 1;
    for (;;)
        pthread_testcancel();
}
[[cccc::test(return = 42)]] int a_testcancel_loop(void) { return cancelled(test_often) ? 42 : 1; }

static void inner(void) {
    pthread_cleanup_push(note, "3");
    pthread_exit((void *)7);
    pthread_cleanup_pop(0);
}
static void *exit_in_a_call(void *arg) {
    pthread_cleanup_push(note, "1");
    pthread_cleanup_push(note, "x");
    pthread_cleanup_pop(0);
    pthread_cleanup_push(note, "a");
    pthread_cleanup_pop(1);
    pthread_cleanup_push(note, "2");
    inner();
    pthread_cleanup_pop(0);
    pthread_cleanup_pop(0);
    return NULL;
}
[[cccc::test(return = 42)]] int handlers_run_newest_first(void) {
    pthread_t t;
    void     *r;
    log_text[0] = 0;
    pthread_create(&t, NULL, exit_in_a_call, NULL);
    pthread_join(t, &r);
    return r == (void *)7 && !strcmp(log_text, "a321") ? 42 : 1;
}

static void *while_disabled(void *arg) {
    int old = -1, again = -1;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &old);
    ready = 1;
    nap(60);
    pthread_testcancel();
    if (old == PTHREAD_CANCEL_ENABLE)
        note("kept");
    pthread_setcancelstate(old, &again);
    pthread_testcancel();
    reached = 1;
    return NULL;
}
[[cccc::test(return = 42)]] int a_disabled_thread_goes_on(void) {
    return cancelled(while_disabled) && !strcmp(log_text, "kept") ? 42 : 1;
}

static pthread_key_t key;
static void          clean_key(void *p) { note(p); }
static void          sleeping_handler(void *p) {
    nap(30); // no cancellation in a handler
    note(p);
}
static void *with_a_key(void *arg) {
    pthread_setspecific(key, "k");
    pthread_cleanup_push(sleeping_handler, "h");
    ready = 1;
    nap(30000);
    pthread_cleanup_pop(0);
    return NULL;
}
[[cccc::test(return = 42)]] int handlers_come_before_key_destructors(void) {
    pthread_key_create(&key, clean_key);
    int ok = cancelled(with_a_key) && !strcmp(log_text, "hk");
    pthread_key_delete(key);
    return ok ? 42 : 1;
}

#ifdef __APPLE__
[[cccc::test(return = 42)]] int a_relative_wait_times_out(void) {
    int rc = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 5 && rc == 0; i++)
        rc = pthread_cond_timedwait_relative_np(&cond, &lock, &(struct timespec){0, 50000000});
    pthread_mutex_unlock(&lock);
    return rc == ETIMEDOUT ? 42 : 1;
}
#endif

static void *end_at_once(void *arg) { return arg; }
[[cccc::test(return = 42)]] int a_finished_thread_keeps_its_result(void) {
    pthread_t t;
    void     *r;
    pthread_create(&t, NULL, end_at_once, "done");
    nap(30);
    return pthread_cancel(t) == 0 && pthread_join(t, &r) == 0 && !strcmp(r, "done") ? 42 : 1;
}
