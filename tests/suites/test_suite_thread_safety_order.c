// CCCC_FLAGS: --testing -fthread-safety
// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// What orders two threads' accesses, and what does not.
#include <cccc/testing.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <threads.h>
#include <unistd.h>

#define QUIET(name)  [[cccc::test(return = 42, reject_stderr = "DETECTED")]] int name(void)
#define RACES(name)  [[cccc::test(return = 42, expect_stderr = "DATA RACE DETECTED")]] int name(void)
#define MIXES(name)  [[cccc::test(return = 42, expect_stderr = "MIXED ATOMIC/NON-ATOMIC")]] int name(void)

static int           data, other;
static mtx_t         m1, m2;
static cnd_t         cond;
static _Atomic int   flag;
static atomic_flag   spin;
static _Atomic int   step; // only used relaxed: takes turns, orders nothing

[[cccc::test_setup]] void reset(void) {
    data = other = 0;
    flag = step = 0;
    atomic_flag_clear(&spin);
    mtx_init(&m1, mtx_plain | mtx_timed);
    mtx_init(&m2, mtx_plain);
    cnd_init(&cond);
}
[[cccc::test_teardown]] void done(void) {
    mtx_destroy(&m1);
    mtx_destroy(&m2);
    cnd_destroy(&cond);
}

static void next(void) {
    atomic_fetch_add_explicit(&step, 1, memory_order_relaxed);
}
static void until(int n) {
    while (atomic_load_explicit(&step, memory_order_relaxed) < n)
        thrd_yield();
}

static thrd_t start(thrd_start_t fn, void *arg) {
    thrd_t t;
    Assert(thrd_create(&t, fn, arg) == thrd_success);
    return t;
}
static int finish(thrd_t t) {
    thrd_join(t, NULL);
    return 42;
}

static int write_data(void *arg) {
    (void)arg;
    data = 42;
    next();
    return 0;
}
static int read_data(void *arg) {
    (void)arg;
    other = data;
    next();
    return 0;
}

// ---- create and join ----

QUIET(read_after_join) {
    finish(start(write_data, NULL));
    return data;
}
QUIET(write_after_join) {
    finish(start(write_data, NULL));
    data++;
    return data - 1;
}
QUIET(write_before_create) {
    finish(start(read_data, NULL));
    data = 42;
    finish(start(read_data, NULL));
    return other;
}
QUIET(one_thread_after_another) {
    finish(start(write_data, NULL));
    finish(start(write_data, NULL));
    return data;
}
RACES(write_and_write) {
    thrd_t t = start(write_data, NULL);
    until(1);
    data = 41;
    return finish(t);
}
RACES(write_then_read) {
    thrd_t t = start(write_data, NULL);
    until(1);
    int seen = data;
    finish(t);
    return seen;
}
RACES(read_then_write) {
    thrd_t t = start(read_data, NULL);
    until(1);
    data = 1;
    return finish(t);
}
QUIET(read_and_read) {
    thrd_t t = start(read_data, NULL);
    until(1);
    int seen = data;
    finish(t);
    return seen + 42;
}
RACES(write_after_create) {
    thrd_t t = start(read_data, NULL);
    data     = 1;
    return finish(t);
}
RACES(two_workers) {
    thrd_t a = start(write_data, NULL), b = start(write_data, NULL);
    finish(a);
    return finish(b);
}

static tss_t key;
static void  write_at_exit(void *p) { *(int *)p = 42; }
static int   set_key(void *arg) { return tss_set(key, arg) == thrd_success; }
QUIET(join_covers_tss_destructors) {
    tss_create(&key, write_at_exit);
    finish(start(set_key, &data));
    tss_delete(key);
    return data;
}

// ---- mutexes and condition variables ----

static int add_locked(void *arg) {
    mtx_lock(arg);
    data++;
    mtx_unlock(arg);
    next();
    return 0;
}
QUIET(same_mutex) {
    thrd_t t = start(add_locked, &m1);
    add_locked(&m1);
    finish(t);
    return data + 40;
}
QUIET(unlock_orders_what_came_before) {
    thrd_t t = start(add_locked, &m1);
    until(1);
    mtx_lock(&m1);
    mtx_unlock(&m1);
    int seen = data;
    finish(t);
    return seen + 41;
}
RACES(different_mutexes) {
    thrd_t t = start(add_locked, &m1);
    until(1);
    add_locked(&m2);
    return finish(t);
}
RACES(only_one_side_locks) {
    thrd_t t = start(add_locked, &m1);
    until(1);
    data = 0;
    return finish(t);
}
RACES(locked_after_unlocked) {
    thrd_t t = start(write_data, NULL);
    until(1);
    add_locked(&m1);
    return finish(t);
}
QUIET(trylock_and_timedlock) {
    thrd_t t = start(add_locked, &m1);
    until(1);
    while (mtx_trylock(&m1) != thrd_success)
        thrd_yield();
    data++;
    mtx_unlock(&m1);
    struct timespec soon = {.tv_sec = 1LL << 33};
    Assert(mtx_timedlock(&m1, &soon) == thrd_success);
    data++;
    mtx_unlock(&m1);
    finish(t);
    return data + 39;
}

static int signal_ready(void *arg) {
    (void)arg;
    mtx_lock(&m1);
    data = 42;
    cnd_signal(&cond);
    mtx_unlock(&m1);
    return 0;
}
QUIET(condition_wait) {
    mtx_lock(&m1);
    thrd_t t = start(signal_ready, NULL);
    while (!data)
        cnd_wait(&cond, &m1);
    mtx_unlock(&m1);
    int seen = data;
    finish(t);
    return seen;
}
QUIET(condition_timedwait) {
    mtx_lock(&m1);
    thrd_t          t    = start(signal_ready, NULL);
    struct timespec soon = {.tv_sec = 1LL << 33};
    while (!data)
        cnd_timedwait(&cond, &m1, &soon);
    mtx_unlock(&m1);
    int seen = data;
    finish(t);
    return seen;
}

// ---- call_once ----

static once_flag once_a = ONCE_FLAG_INIT;
static void      init_data(void) { data = 42; }
static int       init_once(void *arg) {
    call_once(arg, init_data);
    next();
    return data;
}
QUIET(call_once_orders_every_caller) {
    thrd_t t = start(init_once, &once_a);
    until(1);
    call_once(&once_a, init_data);
    int seen = data;
    finish(t);
    return seen;
}

// ---- atomics ----

static int publish(void *arg) {
    (void)arg;
    data = 42;
    atomic_store(&flag, 1);
    return 0;
}
static int publish_release(void *arg) {
    (void)arg;
    data = 42;
    atomic_store_explicit(&flag, 1, memory_order_release);
    return 0;
}
static int publish_relaxed(void *arg) {
    (void)arg;
    data = 42;
    atomic_store_explicit(&flag, 1, memory_order_relaxed);
    return 0;
}
static int publish_plainly(void *arg) {
    (void)arg;
    data = 42;
    flag = 1;
    return 0;
}
static int publish_fence(void *arg) {
    (void)arg;
    data = 42;
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&flag, 1, memory_order_relaxed);
    return 0;
}
static int publish_computed(void *arg) {
    (void)arg;
    memory_order order = *(volatile int *)&other ? memory_order_relaxed
                                                 : memory_order_release;
    data = 42;
    atomic_store_explicit(&flag, 1, order);
    return 0;
}

// `load` waits for the flag with the given expression.
#define CONSUME_WITH(fn, load, after)                                          \
    thrd_t t = start(fn, NULL);                                                \
    while (!(load))                                                            \
        thrd_yield();                                                          \
    after;                                                                     \
    int seen = data;                                                           \
    finish(t);                                                                 \
    return seen
#define LOAD(order) atomic_load_explicit(&flag, memory_order_##order)

QUIET(store_and_load) { CONSUME_WITH(publish, atomic_load(&flag), ); }
QUIET(plain_atomic_use) { CONSUME_WITH(publish_plainly, flag, ); }
QUIET(release_acquire) { CONSUME_WITH(publish_release, LOAD(acquire), ); }
QUIET(computed_order) { CONSUME_WITH(publish_computed, LOAD(acquire), ); }
RACES(relaxed_store) { CONSUME_WITH(publish_relaxed, LOAD(acquire), ); }
RACES(relaxed_load) { CONSUME_WITH(publish_release, LOAD(relaxed), ); }
QUIET(release_fence) { CONSUME_WITH(publish_fence, LOAD(acquire), ); }
QUIET(acquire_fence) {
    CONSUME_WITH(publish_release, LOAD(relaxed),
                 atomic_thread_fence(memory_order_acquire));
}
QUIET(both_fences) {
    CONSUME_WITH(publish_fence, LOAD(relaxed),
                 atomic_thread_fence(memory_order_seq_cst));
}
RACES(signal_fence) {
    CONSUME_WITH(publish_release, LOAD(relaxed),
                 atomic_signal_fence(memory_order_acquire));
}
RACES(relaxed_fence) {
    CONSUME_WITH(publish_release, LOAD(relaxed),
                 atomic_thread_fence(memory_order_relaxed));
}
QUIET(exchange_acquires) {
    CONSUME_WITH(publish_release,
                 atomic_exchange_explicit(&flag, 0, memory_order_acquire), );
}
QUIET(fetch_add_acquires) {
    CONSUME_WITH(publish_release,
                 atomic_fetch_add_explicit(&flag, 0, memory_order_acquire), );
}
RACES(fetch_add_relaxed) {
    CONSUME_WITH(publish_release,
                 atomic_fetch_add_explicit(&flag, 0, memory_order_relaxed), );
}

static bool swap_flag(memory_order success, memory_order failure) {
    int one = 1;
    // Constant orders only: a computed one counts as seq_cst.
    if (success == memory_order_acquire)
        return atomic_compare_exchange_strong_explicit(
            &flag, &one, 2, memory_order_acquire, memory_order_relaxed);
    if (failure == memory_order_acquire) {
        one = 7;
        atomic_compare_exchange_strong_explicit(
            &flag, &one, 2, memory_order_relaxed, memory_order_acquire);
        return one == 1;
    }
    return atomic_compare_exchange_strong_explicit(
        &flag, &one, 2, memory_order_relaxed, memory_order_relaxed);
}
QUIET(compare_exchange_acquires) {
    CONSUME_WITH(publish_release,
                 swap_flag(memory_order_acquire, memory_order_relaxed), );
}
QUIET(failed_compare_exchange_acquires) {
    CONSUME_WITH(publish_release,
                 swap_flag(memory_order_relaxed, memory_order_acquire), );
}
RACES(compare_exchange_relaxed) {
    CONSUME_WITH(publish_release,
                 swap_flag(memory_order_relaxed, memory_order_relaxed), );
}

// A relaxed read-modify-write continues the release sequence; a relaxed store
// ends it.
static int bump_flag(void *arg) {
    (void)arg;
    while (LOAD(relaxed) != 1)
        thrd_yield();
    atomic_fetch_add_explicit(&flag, 1, memory_order_relaxed);
    return 0;
}
static int set_flag(void *arg) {
    (void)arg;
    while (LOAD(relaxed) != 1)
        thrd_yield();
    atomic_store_explicit(&flag, 2, memory_order_relaxed);
    return 0;
}
static int through(thrd_start_t middle) {
    thrd_t a = start(publish_release, NULL), b = start(middle, NULL);
    while (LOAD(relaxed) != 2)
        thrd_yield();
    Assert(LOAD(acquire) == 2);
    int seen = data;
    finish(a);
    finish(b);
    return seen;
}
QUIET(release_sequence) { return through(bump_flag); }
RACES(broken_release_sequence) { return through(set_flag); }

static int spin_add(void *arg) {
    (void)arg;
    while (atomic_flag_test_and_set_explicit(&spin, memory_order_acquire))
        thrd_yield();
    data++;
    atomic_flag_clear_explicit(&spin, memory_order_release);
    next();
    return 0;
}
QUIET(spinlock) {
    thrd_t t = start(spin_add, NULL);
    spin_add(NULL);
    finish(t);
    return data + 40;
}

// ---- host calls ----

// The checker cannot see what a host function waits for, so each one orders.
static int ends[2];
static int write_pipe(void *arg) {
    (void)arg;
    data = 42;
    return write(ends[1], "x", 1) == 1;
}
QUIET(pipe_between_threads) {
    char c;
    Assert(pipe(ends) == 0);
    thrd_t t = start(write_pipe, NULL);
    Assert(read(ends[0], &c, 1) == 1);
    int seen = data;
    finish(t);
    close(ends[0]);
    close(ends[1]);
    return seen;
}

// ---- mixed atomic and plain access ----

static _Atomic int cell;
static int         cell_atomic(void *arg) {
    (void)arg;
    cell = 42;
    next();
    return 0;
}
static int cell_plain(void *arg) {
    (void)arg;
    *(int *)&cell = 42;
    next();
    return 0;
}
MIXES(atomic_then_plain) {
    thrd_t t = start(cell_atomic, NULL);
    until(1);
    int seen = *(int *)&cell;
    finish(t);
    return seen;
}
MIXES(plain_then_atomic) {
    thrd_t t = start(cell_plain, NULL);
    until(1);
    int seen = cell;
    finish(t);
    return seen;
}
QUIET(plain_after_join) {
    finish(start(cell_atomic, NULL));
    return *(int *)&cell;
}
QUIET(plain_before_create) {
    *(int *)&cell = 1;
    finish(start(cell_atomic, NULL));
    return cell;
}

// ---- memory with a new owner ----

static int use_block(void *arg) {
    int *p = malloc(64);
    p[0]   = 41;
    p[0]++;
    *(int *)arg = p[0];
    free(p);
    next();
    return 0;
}
QUIET(freed_block) {
    int    mine = 0, theirs = 0;
    thrd_t t    = start(use_block, &theirs);
    until(1);
    use_block(&mine);
    finish(t);
    return mine;
}

static int write_int(void *arg) {
    *(int *)arg = 1;
    next();
    return 0;
}
static int lend_slot(void) {
    int slot = 0;
    finish(start(write_int, &slot));
    return slot;
}
static int use_slot(void) {
    int  slot;
    int *p = &slot;
    *p     = 41;
    return *p;
}
QUIET(finished_frame) { return lend_slot() + use_slot(); }

static _Thread_local int mine[32];
static int               fill_mine(void *arg) {
    (void)arg;
    for (int i = 0; i < 32; i++)
        mine[i]++;
    return mine[31];
}
QUIET(thread_locals) {
    for (int i = 0; i < 8; i++)
        finish(start(fill_mine, NULL));
    thrd_t t = start(fill_mine, NULL);
    fill_mine(NULL);
    return finish(t);
}

// More threads than the checker keeps numbers for.
QUIET(many_threads) {
    for (int i = 0; i < 200; i++)
        finish(start(write_data, NULL));
    return data;
}
RACES(many_threads_then_a_race) {
    for (int i = 0; i < 200; i++)
        finish(start(write_data, NULL));
    thrd_t t = start(write_data, NULL);
    until(201);
    data = 1;
    return finish(t);
}

// ---- parts of an object ----

static union {
    int  whole;
    char byte[4];
} parts;
static int write_byte(void *arg) {
    parts.byte[*(int *)arg] = 1;
    next();
    return 0;
}
RACES(byte_inside_int) {
    int    third = 2;
    thrd_t t     = start(write_byte, &third);
    until(1);
    parts.whole = 0;
    return finish(t);
}
QUIET(neighbouring_bytes) {
    int    third = 2;
    thrd_t t     = start(write_byte, &third);
    until(1);
    parts.byte[1] = parts.byte[3] = 1;
    return finish(t);
}

static struct {
    char     before;
    unsigned a : 4, b : 4, c : 8;
    char     after;
} fields;
static int write_before(void *arg) {
    (void)arg;
    fields.before = 1;
    next();
    return 0;
}
static int write_after(void *arg) {
    (void)arg;
    fields.after = 1;
    next();
    return 0;
}
static int write_field_a(void *arg) {
    (void)arg;
    fields.a = 1;
    next();
    return 0;
}
static int touch_c(thrd_start_t fn) {
    thrd_t t = start(fn, NULL);
    until(1);
    fields.c = 40;
    int seen = fields.c;
    finish(t);
    return seen + 2;
}
QUIET(bit_field_and_member_before) { return touch_c(write_before); }
QUIET(bit_field_and_member_after) { return touch_c(write_after); }
// Adjacent bit-fields are one memory location.
RACES(adjacent_bit_fields) { return touch_c(write_field_a); }
