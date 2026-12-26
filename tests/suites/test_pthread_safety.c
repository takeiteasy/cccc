// CCCC_FLAGS: --testing -fthread-safety
// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// What <pthread.h> calls order, and the lock mistakes they show.
#include <cccc/testing.h>
#include <errno.h>
#include <pthread.h>
#include <unistd.h>

#define QUIET(name)  [[cccc::test(return = 42, reject_stderr = "DETECTED|detected")]] int name(void)
#define RACES(name)  [[cccc::test(return = 42, expect_stderr = "DATA RACE DETECTED")]] int name(void)

static int              data;
static pthread_mutex_t  a = PTHREAD_MUTEX_INITIALIZER, b = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t   cond = PTHREAD_COND_INITIALIZER;
static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static pthread_once_t   once = PTHREAD_ONCE_INIT;

static int both(void *(*f)(void *), void *(*g)(void *)) {
    pthread_t t, u;
    data = 0;
    pthread_create(&t, NULL, f, NULL);
    pthread_create(&u, NULL, g, NULL);
    pthread_join(t, NULL);
    pthread_join(u, NULL);
    return data >= 0 ? 42 : 1;
}

static void *add_locked(void *arg) {
    pthread_mutex_lock(&a);
    data++;
    pthread_mutex_unlock(&a);
    return NULL;
}
static void *add_under_b(void *arg) {
    pthread_mutex_lock(&b);
    data++;
    pthread_mutex_unlock(&b);
    return NULL;
}
static void *add_beside_the_lock(void *arg) {
    data++;
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    return NULL;
}
QUIET(one_mutex) { return both(add_locked, add_locked); }
RACES(two_mutexes) { return both(add_locked, add_under_b); }
RACES(outside_the_mutex) { return both(add_beside_the_lock, add_beside_the_lock); }

static void *read_shared(void *arg) {
    pthread_rwlock_rdlock(&rw);
    int v = data;
    pthread_rwlock_unlock(&rw);
    return (void *)(long)v;
}
static void *write_shared(void *arg) {
    pthread_rwlock_wrlock(&rw);
    data++;
    pthread_rwlock_unlock(&rw);
    return NULL;
}
static void *write_as_a_reader(void *arg) {
    pthread_rwlock_rdlock(&rw);
    data++;
    pthread_rwlock_unlock(&rw);
    return NULL;
}
QUIET(reader_and_writer) { return both(read_shared, write_shared); }
QUIET(writers) { return both(write_shared, write_shared); }
RACES(writing_under_a_read_lock) { return both(write_as_a_reader, write_as_a_reader); }

static void *signal_ready(void *arg) {
    pthread_mutex_lock(&a);
    data = 1;
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&a);
    return NULL;
}
static void *wait_ready(void *arg) {
    pthread_mutex_lock(&a);
    while (!data)
        pthread_cond_wait(&cond, &a);
    data++;
    pthread_mutex_unlock(&a);
    return NULL;
}
QUIET(a_condition_wait) { return both(wait_ready, signal_ready); }

static void set_up(void) { data = 5; }
static void *use_once(void *arg) {
    pthread_once(&once, set_up);
    return (void *)(long)data;
}
QUIET(once_orders_its_callers) { return both(use_once, use_once); }

static void *add_plain(void *arg) {
    data++;
    return NULL;
}
QUIET(create_and_join) {
    pthread_t t;
    data = 1;
    pthread_create(&t, NULL, add_plain, NULL);
    pthread_join(t, NULL);
    return data == 2 ? 42 : 1;
}

QUIET(a_recursive_mutex) {
    pthread_mutexattr_t attr;
    pthread_mutex_t     m;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&m, &attr);
    int bad = pthread_mutex_lock(&m) || pthread_mutex_lock(&m) || pthread_mutex_unlock(&m) || pthread_mutex_unlock(&m);
    pthread_mutex_destroy(&m);
    return bad ? 1 : 42;
}

[[cccc::test(return = 42, expect_stderr = "double-lock detected")]]
int a_double_lock(void) {
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    int rc = pthread_mutex_lock(&m);
    pthread_mutex_unlock(&m);
    return rc == EDEADLK ? 42 : 1;
}

[[cccc::test(return = 42, expect_stderr = "LOCK ORDER INVERSION")]]
int two_orders(void) {
    pthread_mutex_lock(&a);
    pthread_mutex_lock(&b);
    pthread_mutex_unlock(&b);
    pthread_mutex_unlock(&a);
    pthread_mutex_lock(&b);
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return 42;
}
