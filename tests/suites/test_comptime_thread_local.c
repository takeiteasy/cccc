// CCCC_FLAGS: --testing --comptime-allow=thread

// Comptime code has its own thread-locals: they start from their initializers,
// keep their values between comptime calls and never touch the program's copy.
// A thread comptime code starts gets a copy of its own.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stdlib.h>
#include <threads.h>
#include <time.h>

_Thread_local int tl_n = 40;
_Thread_local int tl_bumps;
_Thread_local int tl_own = 40;

[[cccc::comptime]]
Node *tl_read(void) {
    return MakeIntLiteral(tl_n + 2);
}

[[cccc::comptime]]
Node *tl_bump(void) {
    tl_bumps++;
    return MakeIntLiteral(tl_bumps);
}

[[cccc::comptime]]
int ct_five(void *arg) {
    (void)arg;
    return 5;
}

[[cccc::comptime]]
int ct_exit_five(void *arg) {
    (void)arg;
    thrd_exit(5);
}

[[cccc::comptime]]
int ct_run(thrd_start_t fn) {
    thrd_t t;
    int    r = 0;
    if (thrd_create(&t, fn, NULL) != thrd_success ||
        thrd_join(t, &r) != thrd_success)
        return -1;
    return r;
}

[[cccc::comptime]]
Node *ct_join(void) {
    return MakeIntLiteral(ct_run(ct_five) + 37);
}

[[cccc::comptime]]
Node *ct_join_exit(void) {
    return MakeIntLiteral(ct_run(ct_exit_five) + 37);
}

// Each side holds frames while the other enters and leaves its own.
typedef struct {
    mtx_t gate; // held by the parent until it has called and returned
    mtx_t lock;
    int   ready;
} Handoff;

[[cccc::comptime]]
int ct_depth(int n) {
    return n ? ct_depth(n - 1) + 1 : 0;
}

[[cccc::comptime]]
int ct_park(Handoff *h, int n) {
    if (n)
        return ct_park(h, n - 1) + 1;
    mtx_lock(&h->lock);
    h->ready = 1;
    mtx_unlock(&h->lock);
    mtx_lock(&h->gate);
    mtx_unlock(&h->gate);
    return 0;
}

[[cccc::comptime]]
int ct_parked_child(void *arg) {
    return ct_park(arg, 3);
}

[[cccc::comptime]]
int ct_wait_ready(Handoff *h) {
    for (;;) {
        mtx_lock(&h->lock);
        int ready = h->ready;
        mtx_unlock(&h->lock);
        if (ready)
            return 0;
        thrd_yield();
    }
}

[[cccc::comptime]]
Handoff *ct_handoff(void) {
    Handoff *h = calloc(1, sizeof *h);
    mtx_init(&h->gate, mtx_plain);
    mtx_init(&h->lock, mtx_plain);
    return h;
}

[[cccc::comptime]]
void ct_handoff_free(Handoff *h) {
    mtx_destroy(&h->gate);
    mtx_destroy(&h->lock);
    free(h);
}

[[cccc::comptime]]
int ct_parent_calls_while_child_parked(void) {
    Handoff *h = ct_handoff();
    mtx_lock(&h->gate);
    thrd_t t;
    int    r = -100;
    if (thrd_create(&t, ct_parked_child, h) != thrd_success)
        return -1;
    ct_wait_ready(h);
    int d = ct_depth(4);
    mtx_unlock(&h->gate);
    thrd_join(t, &r);
    ct_handoff_free(h);
    return d + r;
}

[[cccc::comptime]]
int ct_join_deep(int n) {
    if (n)
        return ct_join_deep(n - 1) + 1;
    Handoff *h = ct_handoff();
    thrd_t   t;
    int      r = -100;
    if (thrd_create(&t, ct_parked_child, h) != thrd_success)
        return -100;
    thrd_join(t, &r);
    ct_handoff_free(h);
    return r == 3 ? 0 : -100;
}

[[cccc::comptime]]
Node *ct_interleave(void) {
    return MakeIntLiteral(ct_parent_calls_while_child_parked() +
                          ct_join_deep(4));
}

[[cccc::comptime]]
int ct_own_copy(void *arg) {
    (void)arg;
    int seen = tl_own;
    tl_own   = 7;
    return seen;
}

[[cccc::comptime]]
Node *ct_thread_copy(void) {
    tl_own = 99;
    int seen = ct_run(ct_own_copy);
    return MakeIntLiteral(seen * 1000 + tl_own);
}

[[cccc::comptime]]
int *ct_flag(void) {
    static int flag;
    return &flag;
}

[[cccc::comptime]]
int ct_late(void *arg) {
    (void)arg;
    struct timespec d = {0, 20000000};
    thrd_sleep(&d, NULL);
    *ct_flag() = 1;
    return 0;
}

[[cccc::comptime]]
Node *ct_detach_late(void) {
    thrd_t t;
    thrd_create(&t, ct_late, NULL);
    thrd_detach(t);
    // Lets the thread start and sleep, so the call ends it mid-sleep.
    struct timespec d = {0, 5000000};
    thrd_sleep(&d, NULL);
    return MakeIntLiteral(*ct_flag());
}

[[cccc::comptime]]
Node *ct_flag_now(void) {
    return MakeIntLiteral(*ct_flag());
}

[[cccc::test]]
void test_comptime_reads_thread_local(void) {
    AssertEq(tl_read(), 42);
}

[[cccc::test]]
void test_comptime_thread_local_keeps_its_value(void) {
    int first  = tl_bump();
    int second = tl_bump();
    AssertEq(first, 1);
    AssertEq(second, 2);
    AssertEq(tl_bumps, 0);
    AssertEq(tl_n, 40);
}

[[cccc::test]]
void test_comptime_thread_returns(void) {
    AssertEq(ct_join(), 42);
}

[[cccc::test]]
void test_comptime_thread_exits(void) {
    AssertEq(ct_join_exit(), 42);
}

[[cccc::test]]
void test_comptime_threads_interleave_frames(void) {
    // 4 + 3 from the parked child, then 4 around a joined child.
    AssertEq(ct_interleave(), 11);
}

[[cccc::test]]
void test_comptime_thread_has_its_own_thread_local(void) {
    AssertEq(ct_thread_copy(), 40099);
    AssertEq(tl_own, 40);
}

[[cccc::test]]
void test_comptime_call_ends_its_threads(void) {
    AssertEq(ct_detach_late(), 0);
    AssertEq(ct_flag_now(), 0);
}
