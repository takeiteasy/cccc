// <pthread.h> and <sched.h>, on the host's own objects.
#define _GNU_SOURCE // glibc: pthread_setname_np
#include <cccc/testing.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static struct timespec in_ms(long ms) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += ms * 1000000;
    t.tv_sec += t.tv_nsec / 1000000000;
    t.tv_nsec %= 1000000000;
    return t;
}

static void nap(long ms) {
    struct timespec t = {0, ms * 1000000};
    nanosleep(&t, NULL);
}

// ---- Threads ----

static void *give_back(void *arg) { return arg; }
static void *exit_with(void *arg) {
    pthread_exit(arg);
    return NULL;
}

[[cccc::test(return = 42)]] int a_result_is_a_whole_pointer(void) {
    void     *wide = (void *)0x123456789abcL, *a = NULL, *b = NULL;
    pthread_t t, u;
    if (pthread_create(&t, NULL, give_back, wide) || pthread_create(&u, NULL, exit_with, wide))
        return 1;
    if (pthread_join(t, &a) || pthread_join(u, &b))
        return 2;
    return a == wide && b == wide ? 42 : 3;
}

static void *who_am_i(void *arg) {
    *(pthread_t *)arg = pthread_self();
    return NULL;
}

[[cccc::test(return = 42)]] int the_handle_is_the_threads_own(void) {
    pthread_t t, seen;
    pthread_create(&t, NULL, who_am_i, &seen);
    pthread_t copy = t;
    pthread_join(t, NULL);
    return pthread_equal(copy, seen) && !pthread_equal(copy, pthread_self()) ? 42 : 1;
}

[[cccc::test(return = 42)]] int joining_yourself_is_a_deadlock(void) {
    return pthread_join(pthread_self(), NULL) == EDEADLK ? 42 : 1;
}

static pthread_mutex_t done_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  done_cond = PTHREAD_COND_INITIALIZER;
static int             done;

static void *finish(void *arg) {
    pthread_mutex_lock(&done_lock);
    done++;
    pthread_cond_signal(&done_cond);
    pthread_mutex_unlock(&done_lock);
    return arg;
}

static void wait_done(int n) {
    pthread_mutex_lock(&done_lock);
    while (done < n)
        pthread_cond_wait(&done_cond, &done_lock);
    done = 0;
    pthread_mutex_unlock(&done_lock);
}

[[cccc::test(return = 42)]] int detached_threads_finish(void) {
    pthread_attr_t attr;
    int            state = -1;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_getdetachstate(&attr, &state);
    for (int i = 0; i < 20; i++) {
        pthread_t t;
        if (pthread_create(&t, i % 2 ? &attr : NULL, finish, NULL))
            return 1;
        if (i % 2 == 0 && pthread_detach(t))
            return 2;
    }
    pthread_attr_destroy(&attr);
    wait_done(20);
    return state == PTHREAD_CREATE_DETACHED ? 42 : 3;
}

static int dig(int n) {
    volatile char fill[256];
    fill[0] = (char)n;
    return n ? dig(n - 1) + (fill[0] == (char)n) : 0;
}
static void *dig_deep(void *arg) { return (void *)(long)dig(40); }

[[cccc::test(return = 42)]] int a_small_stack_still_runs(void) {
    pthread_attr_t attr;
    size_t         size = 0;
    void          *r;
    pthread_t      t;
    pthread_attr_init(&attr);
    if (pthread_attr_setstacksize(&attr, 262144))
        return 1;
    pthread_attr_getstacksize(&attr, &size);
    if (pthread_create(&t, &attr, dig_deep, NULL))
        return 2;
    pthread_attr_destroy(&attr);
    pthread_join(t, &r);
    return size == 262144 && (long)r == 40 ? 42 : 3;
}

static void *name_me(void *arg) {
#ifdef __APPLE__
    pthread_setname_np("worker");
#else
    pthread_setname_np(pthread_self(), "worker");
#endif
    pthread_getname_np(pthread_self(), arg, 32);
    return NULL;
}

[[cccc::test(return = 42)]] int a_thread_has_a_name(void) {
    char      name[32] = "";
    pthread_t t;
    pthread_create(&t, NULL, name_me, name);
    pthread_join(t, NULL);
    return strcmp(name, "worker") == 0 ? 42 : 1;
}

// ---- Mutexes ----

struct queue {
    pthread_mutex_t lock;
    pthread_cond_t  ready;
    int             items;
};
static pthread_mutex_t counter_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t locks[2]     = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER};
static struct queue    queue = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0};
static struct queue    named = {.items = 5, .lock = PTHREAD_MUTEX_INITIALIZER};
static int             counter;

static void *count(void *arg) {
    for (int i = 0; i < 2000; i++) {
        pthread_mutex_lock(&counter_lock);
        counter++;
        pthread_mutex_unlock(&counter_lock);
    }
    return NULL;
}

[[cccc::test(return = 42)]] int a_mutex_keeps_a_count(void) {
    pthread_t t[4];
    counter = 0;
    for (int i = 0; i < 4; i++)
        pthread_create(&t[i], NULL, count, NULL);
    for (int i = 0; i < 4; i++)
        pthread_join(t[i], NULL);
    return counter == 8000 ? 42 : 1;
}

static int usable(pthread_mutex_t *m) {
    return pthread_mutex_lock(m) == 0 && pthread_mutex_trylock(m) == EBUSY && pthread_mutex_unlock(m) == 0;
}

[[cccc::test(return = 42)]] int initializers_work_everywhere(void) {
    pthread_mutex_t        local  = PTHREAD_MUTEX_INITIALIZER;
    struct queue           nested = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 1};
    static pthread_mutex_t inner  = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_t        assigned;
    assigned = (pthread_mutex_t)PTHREAD_MUTEX_INITIALIZER;
    return usable(&local) && usable(&nested.lock) && usable(&inner) && usable(&assigned) && usable(&locks[1]) &&
                   usable(&named.lock) && named.items == 5
               ? 42
               : 1;
}

[[cccc::test(return = 42)]] int mutex_types(void) {
    pthread_mutexattr_t attr;
    pthread_mutex_t     m;
    int                 type = -1;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutexattr_gettype(&attr, &type);
    pthread_mutex_init(&m, &attr);
    if (type != PTHREAD_MUTEX_RECURSIVE || pthread_mutex_lock(&m) || pthread_mutex_lock(&m))
        return 1;
    if (pthread_mutex_unlock(&m) || pthread_mutex_unlock(&m) || pthread_mutex_destroy(&m))
        return 2;
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_ERRORCHECK);
    pthread_mutex_init(&m, &attr);
    pthread_mutexattr_destroy(&attr);
    if (pthread_mutex_lock(&m) || pthread_mutex_lock(&m) != EDEADLK)
        return 3;
    if (pthread_mutex_unlock(&m) || pthread_mutex_unlock(&m) != EPERM)
        return 4;
    pthread_mutex_destroy(&m);
    return 42;
}

[[cccc::test(return = 42)]] int recursive_and_checking_initializers(void) {
#ifdef __APPLE__
    static pthread_mutex_t r = PTHREAD_RECURSIVE_MUTEX_INITIALIZER, e = PTHREAD_ERRORCHECK_MUTEX_INITIALIZER;
#else
    static pthread_mutex_t r = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP, e = PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP;
#endif
    if (pthread_mutex_lock(&r) || pthread_mutex_lock(&r) || pthread_mutex_unlock(&r) || pthread_mutex_unlock(&r))
        return 1;
    return pthread_mutex_lock(&e) == 0 && pthread_mutex_lock(&e) == EDEADLK && pthread_mutex_unlock(&e) == 0 ? 42 : 2;
}

// ---- Condition variables ----

static void *produce(void *arg) {
    for (int i = 0; i < 100; i++) {
        pthread_mutex_lock(&queue.lock);
        queue.items++;
        pthread_cond_broadcast(&queue.ready);
        pthread_mutex_unlock(&queue.lock);
    }
    return NULL;
}
static void *consume(void *arg) {
    for (int i = 0; i < 50; i++) {
        pthread_mutex_lock(&queue.lock);
        while (!queue.items)
            pthread_cond_wait(&queue.ready, &queue.lock);
        queue.items--;
        pthread_mutex_unlock(&queue.lock);
    }
    return NULL;
}

[[cccc::test(return = 42)]] int consumers_empty_the_queue(void) {
    pthread_t t[3];
    pthread_create(&t[0], NULL, consume, NULL);
    pthread_create(&t[1], NULL, consume, NULL);
    pthread_create(&t[2], NULL, produce, NULL);
    for (int i = 0; i < 3; i++)
        pthread_join(t[i], NULL);
    return queue.items == 0 ? 42 : 1;
}

[[cccc::test(return = 42)]] int a_timed_wait_gives_up(void) {
    struct timespec until = in_ms(20);
    pthread_mutex_lock(&queue.lock);
    int rc = pthread_cond_timedwait(&queue.ready, &queue.lock, &until);
    int held = pthread_mutex_trylock(&queue.lock) == EBUSY;
    pthread_mutex_unlock(&queue.lock);
    return rc == ETIMEDOUT && held ? 42 : 1;
}

// ---- Read-write locks ----

static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static int              shared, wrong, readers, most_readers;

static void *read_shared(void *arg) {
    for (int i = 0; i < 10; i++) {
        pthread_rwlock_rdlock(&rw);
        int before = shared;
        pthread_mutex_lock(&counter_lock);
        if (++readers > most_readers)
            most_readers = readers;
        pthread_mutex_unlock(&counter_lock);
        nap(1);
        pthread_mutex_lock(&counter_lock);
        readers--;
        wrong += shared != before;
        pthread_mutex_unlock(&counter_lock);
        pthread_rwlock_unlock(&rw);
    }
    return NULL;
}
static void *write_shared(void *arg) {
    for (int i = 0; i < 10; i++) {
        pthread_rwlock_wrlock(&rw);
        shared++;
        nap(1);
        shared++;
        pthread_rwlock_unlock(&rw);
    }
    return NULL;
}

[[cccc::test(return = 42)]] int readers_share_and_writers_do_not(void) {
    pthread_t t[4];
    for (int i = 0; i < 4; i++)
        pthread_create(&t[i], NULL, i ? read_shared : write_shared, NULL);
    for (int i = 0; i < 4; i++)
        pthread_join(t[i], NULL);
    if (wrong || shared != 20)
        return 1;
    pthread_rwlock_rdlock(&rw);
    int blocked = pthread_rwlock_trywrlock(&rw), shared_ok = pthread_rwlock_tryrdlock(&rw);
    pthread_rwlock_unlock(&rw);
    pthread_rwlock_unlock(&rw);
    return blocked == EBUSY && shared_ok == 0 && most_readers > 1 ? 42 : 2;
}

// ---- Once and keys ----

static pthread_once_t once = PTHREAD_ONCE_INIT, nested_once = PTHREAD_ONCE_INIT;
static int            inits, seen_before;

static void init_nested(void) { inits += 10; }
static void init_slowly(void) {
    nap(10);
    pthread_once(&nested_once, init_nested);
    inits++;
}
static void *use_once(void *arg) {
    pthread_once(&once, init_slowly);
    pthread_mutex_lock(&counter_lock);
    seen_before += inits != 11;
    pthread_mutex_unlock(&counter_lock);
    return NULL;
}

[[cccc::test(return = 42)]] int once_runs_once_and_others_wait(void) {
    pthread_t t[4];
    for (int i = 0; i < 4; i++)
        pthread_create(&t[i], NULL, use_once, NULL);
    for (int i = 0; i < 4; i++)
        pthread_join(t[i], NULL);
    return inits == 11 && seen_before == 0 ? 42 : 1;
}

static pthread_key_t key, plain_key;
static int           destroyed;

static void destroy(void *p) {
    pthread_mutex_lock(&counter_lock);
    destroyed += *(int *)p;
    pthread_mutex_unlock(&counter_lock);
    free(p);
}
static void *keep(void *arg) {
    if (pthread_getspecific(key))
        return NULL;
    int *p = malloc(sizeof *p);
    *p     = (int)(long)arg;
    pthread_setspecific(key, p);
    pthread_setspecific(plain_key, arg);
    int mine = pthread_getspecific(key) == p && pthread_getspecific(plain_key) == arg;
    if (*p == 2)
        pthread_exit((void *)(long)mine);
    return (void *)(long)mine;
}

[[cccc::test(return = 42)]] int keys_are_per_thread_and_destroyed(void) {
    pthread_t t, u;
    void     *a, *b;
    if (pthread_key_create(&key, destroy) || pthread_key_create(&plain_key, NULL))
        return 1;
    pthread_create(&t, NULL, keep, (void *)1);
    pthread_create(&u, NULL, keep, (void *)2);
    pthread_join(t, &a);
    pthread_join(u, &b);
    if (!a || !b || destroyed != 3)
        return 2;
    return pthread_key_delete(key) == 0 && pthread_key_delete(plain_key) == 0 ? 42 : 3;
}

// ---- Scheduling ----

static volatile int turn;
static void *take_turn(void *arg) {
    while (!turn)
        sched_yield();
    turn = 2;
    return NULL;
}

[[cccc::test(return = 42)]] int sched_yield_lets_others_run(void) {
    pthread_t t;
    pthread_create(&t, NULL, take_turn, NULL);
    turn = 1;
    while (turn != 2)
        sched_yield();
    pthread_join(t, NULL);
    struct sched_param param;
    int                policy;
    if (pthread_getschedparam(pthread_self(), &policy, &param))
        return 1;
    return sched_get_priority_min(SCHED_FIFO) <= sched_get_priority_max(SCHED_FIFO) ? 42 : 2;
}

#ifdef __linux__
static pthread_barrier_t  barrier;
static pthread_spinlock_t spin;
static int                serial, spun;

static void *meet(void *arg) {
    if (pthread_barrier_wait(&barrier) == PTHREAD_BARRIER_SERIAL_THREAD) {
        pthread_spin_lock(&spin);
        serial++;
        pthread_spin_unlock(&spin);
    }
    for (int i = 0; i < 500; i++) {
        pthread_spin_lock(&spin);
        spun++;
        pthread_spin_unlock(&spin);
    }
    return NULL;
}

[[cccc::test(return = 42)]] int barriers_and_spinlocks(void) {
    pthread_t t[3];
    pthread_spin_init(&spin, PTHREAD_PROCESS_PRIVATE);
    pthread_barrier_init(&barrier, NULL, 3);
    for (int i = 0; i < 3; i++)
        pthread_create(&t[i], NULL, meet, NULL);
    for (int i = 0; i < 3; i++)
        pthread_join(t[i], NULL);
    pthread_barrier_destroy(&barrier);
    pthread_spin_destroy(&spin);
    return serial == 1 && spun == 1500 ? 42 : 1;
}

static void *try_timed(void *arg) {
    struct timespec until = in_ms(20);
    int             a = pthread_mutex_timedlock(&locks[0], &until), b = pthread_rwlock_timedrdlock(&rw, &until),
        c = pthread_rwlock_timedwrlock(&rw, &until);
    return (void *)(long)(a == ETIMEDOUT && b == ETIMEDOUT && c == ETIMEDOUT);
}

[[cccc::test(return = 42)]] int timed_locks_give_up(void) {
    pthread_t t;
    void     *ok;
    pthread_mutex_lock(&locks[0]);
    pthread_rwlock_wrlock(&rw);
    pthread_create(&t, NULL, try_timed, NULL);
    pthread_join(t, &ok);
    pthread_rwlock_unlock(&rw);
    pthread_mutex_unlock(&locks[0]);
    return ok ? 42 : 1;
}
#endif
