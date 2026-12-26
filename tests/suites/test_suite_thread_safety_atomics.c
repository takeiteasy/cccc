// CCCC_FLAGS: --testing -fthread-safety
// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// Naming an _Atomic object is an atomic access; reaching it through a pointer
// to a plain type is not.
#include <cccc/testing.h>
#include <stdatomic.h>
#include <threads.h>

enum Step { START, DONE };
struct Shared {
    int          pad;
    _Atomic int  n;
    int *_Atomic p;
};

static _Atomic int           count, elems[4], done;
static _Atomic long long     big;
static _Atomic short         half;
static _Atomic unsigned char byte;
static _Atomic unsigned      word;
static _Atomic bool          flag;
static _Atomic enum Step     step;
static _Atomic _BitInt(20)   bits;
static struct Shared         shared;
static int                   plain, target;

static int with(thrd_start_t fn, void *arg, int (*body)(void *)) {
    thrd_t t;
    thrd_create(&t, fn, arg);
    int result = body(arg);
    thrd_join(t, NULL);
    return result;
}

static int bump(void *arg) {
    (void)arg;
    for (int i = 0; i < 21; i++) {
        count++;
        thrd_yield();
    }
    return 0;
}
static int bump_and_wait(void *arg) {
    bump(arg);
    while (count < 42)
        thrd_yield();
    return count;
}
[[cccc::test(return = 42, reject_stderr = "DETECTED")]]
int increments(void) { return with(bump, NULL, bump_and_wait); }

static int store_all(void *arg) {
    _Atomic int *local = arg;
    *local   = 1;
    big      = -(1LL << 40);
    half     = -2;
    byte     = 200;
    word     = 4000000000u;
    flag     = true;
    step     = DONE;
    bits     = -5;
    shared.n = 3;
    shared.p = &target;
    for (int i = 0; i < 4; i++)
        elems[i] = i + 1;
    done = 1;
    return 0;
}
static int read_all(void *arg) {
    _Atomic int   *local = arg;
    struct Shared *s     = &shared;
    int            sum   = 0;
    while (!done)
        thrd_yield();
    for (int i = 0; i < 4; i++)
        sum += elems[i];
    AssertEq(sum, 10);
    AssertEq(*local, 1);
    Assert(big == -(1LL << 40));
    AssertEq(half, -2);
    AssertEq(byte, 200);
    Assert(word == 4000000000u);
    Assert(flag && step == DONE && bits == -5);
    Assert(s->n == 3 && s->p == &target);
    return 42;
}
[[cccc::test(return = 42, reject_stderr = "DETECTED")]]
int every_type(void) {
    _Atomic int local = 0;
    return with(store_all, (void *)&local, read_all);
}
[[cccc::test(return = 42, reject_stderr = "DETECTED",
             flags = "-3 -fthread-safety")]]
int every_type_checked(void) {
    _Atomic int local = 0;
    return with(store_all, (void *)&local, read_all);
}

static int store_plain(void *arg) {
    (void)arg;
    count = 42;
    return 0;
}
static int store_macro(void *arg) {
    (void)arg;
    atomic_store(&count, 42);
    return 0;
}
static int read_cast(void *arg) {
    (void)arg;
    while (count != 42)
        thrd_yield();
    return *(int *)&count;
}
// Reads through the cast while `fn`'s thread is still running.
static _Atomic int stored, read_it;
static int         store_and_stay(void *arg) {
    (*(thrd_start_t *)arg)(NULL);
    atomic_store_explicit(&stored, 1, memory_order_relaxed);
    while (!read_it)
        thrd_yield();
    return 0;
}
static int read_cast_only(thrd_start_t fn) {
    thrd_t t;
    stored = read_it = 0;
    thrd_create(&t, store_and_stay, &fn);
    while (!atomic_load_explicit(&stored, memory_order_relaxed))
        thrd_yield();
    int seen = *(int *)&count;
    read_it  = 1;
    thrd_join(t, NULL);
    return seen;
}
[[cccc::test(return = 42, expect_stderr = "MIXED ATOMIC/NON-ATOMIC")]]
int cast_after_plain_store(void) { return read_cast_only(store_plain); }
[[cccc::test(return = 42, expect_stderr = "MIXED ATOMIC/NON-ATOMIC")]]
int cast_after_macro_store(void) { return read_cast_only(store_macro); }
[[cccc::test(return = 42, reject_stderr = "DATA RACE")]]
int cast_is_not_a_race(void) { return with(store_plain, NULL, read_cast); }

static int store_int(void *arg) {
    (void)arg;
    plain = 42;
    return 0;
}
static int read_int(void *arg) {
    (void)arg;
    while (plain != 42)
        thrd_yield();
    return 42;
}
[[cccc::test(return = 42, expect_stderr = "DATA RACE DETECTED")]]
int plain_int_races(void) { return with(store_int, NULL, read_int); }

static double unmarked;
static int store_double(void *arg) {
    (void)arg;
    unmarked = 42;
    return 0;
}
static int exchange_double(void *arg) {
    (void)arg;
    double one = 1, old;
    __atomic_exchange(&unmarked, &one, &old, __ATOMIC_SEQ_CST);
    return 42;
}
[[cccc::test(return = 42, expect_stderr = "MIXED ATOMIC/NON-ATOMIC")]]
int object_exchange_after_plain_store(void) { return with(store_double, NULL, exchange_double); }
