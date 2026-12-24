// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// What `once` hooks set up must hold in tests that need different flags.
#include <cccc/testing.h>
#include <stdlib.h>
#include <threads.h>

static int add_one(int x) {
    return x + 1;
}
static int forty_two(void) {
    int a[4] = {0};
    for (int i = 0; i < 4; i++)
        a[i] = add_one(41);
    return a[2];
}
static int minus_one(void) {
    return -1;
}

static int (*answer)(void) = minus_one;
static int *block;
static int  live; // setups minus teardowns
static int  outer, inner;
static int  named;

[[cccc::test_setup(name = "named_*", once)]]
void name_up(void) {
    named = 42;
}

[[cccc::test_setup(suite = "state", once)]]
void state_up(void) {
    answer = forty_two;
    block  = malloc(sizeof *block);
    *block = 42;
    live++;
}
[[cccc::test_teardown(suite = "state", once)]]
void state_down(void) {
    free(block);
    live--;
}

[[cccc::test(suite = "state", return = 42)]]
int pointer_plain(void) { return answer(); }
[[cccc::test(suite = "state", return = 42, flags = "-3")]]
int pointer_three(void) { return answer(); }
[[cccc::test(suite = "state", return = 42, flags = "-2")]]
int block_two(void) { return *block; }
[[cccc::test(suite = "state", return = 42)]]
int pointer_plain_again(void) { return answer(); }
[[cccc::test(suite = "state", return = 1, flags = "-3")]]
int set_up_once(void) { return live; }

[[cccc::test_setup(suite = "outer", once, inherit)]]
void outer_up(void) {
    outer = 20;
}
[[cccc::test_setup(suite = "outer/inner", once)]]
void inner_up(void) {
    inner = outer + 2;
}

[[cccc::test(suite = "outer/inner", return = 42, flags = "-3")]]
int nested_three(void) { return outer + inner; }
[[cccc::test(suite = "outer/inner", return = 42)]]
int nested_plain(void) { return outer + inner; }
[[cccc::test(suite = "outer", return = 20, flags = "-2")]]
int left_inner(void) { return outer + inner; }

[[cccc::test(return = 42)]]
int named_plain(void) { return named; }
[[cccc::test(return = 42, flags = "-3")]]
int named_three(void) { return named; }
[[cccc::test(return = 42)]]
int unnamed_after(void) { return named; }

// Threads that run through their suite's tests. The first hook stops its own;
// the second leaves that to the harness.
static _Atomic int stop, ticks;
static thrd_t      workers[4];

static int work(void *arg) {
    (void)arg;
    while (!stop) {
        ticks++;
        thrd_yield();
    }
    return 0;
}
static int beside_workers(void) {
    int from = ticks;
    while (ticks < from + 8)
        thrd_yield();
    return 42;
}

[[cccc::test_setup(suite = "joined", once)]]
void joined_up(void) {
    for (int i = 0; i < 4; i++)
        AssertEq(thrd_create(&workers[i], work, NULL), thrd_success);
}
[[cccc::test_teardown(suite = "joined", once)]]
void joined_down(void) {
    stop = 1;
    for (int i = 0; i < 4; i++)
        AssertEq(thrd_join(workers[i], NULL), thrd_success);
}

[[cccc::test_setup(suite = "left", once)]]
void left_up(void) {
    joined_up();
    for (int i = 0; i < 4; i++)
        thrd_detach(workers[i]);
}

#define WORKER_TESTS(s)                                                        \
    [[cccc::test(suite = #s, return = 42)]]                                    \
    int s##_1(void) { return beside_workers(); }                               \
    [[cccc::test(suite = #s, return = 42, flags = "-2")]]                      \
    int s##_2(void) { return beside_workers(); }                               \
    [[cccc::test(suite = #s, return = 42, flags = "-3")]]                      \
    int s##_3(void) { return beside_workers(); }                               \
    [[cccc::test(suite = #s, return = 42, flags = "-2")]]                      \
    int s##_4(void) { return beside_workers(); }                               \
    [[cccc::test(suite = #s, return = 42)]]                                    \
    int s##_5(void) { return beside_workers(); }                               \
    [[cccc::test(suite = #s, return = 42, flags = "-3")]]                      \
    int s##_6(void) { return beside_workers(); }

WORKER_TESTS(joined)
WORKER_TESTS(left)

static int whole_run;
[[cccc::test_setup(once)]]
void run_up(void) { whole_run += 42; }
// Declared before the suite it is nested in.
[[cccc::test_setup(suite = "tree/leaf", once)]]
void leaf_up(void) { inner = outer + 2; }
[[cccc::test_setup(suite = "tree", once, inherit)]]
void tree_up(void) { outer = 40; }

[[cccc::test(suite = "tree", return = 42)]]
int run_state_in_suite(void) { return whole_run; }
[[cccc::test(suite = "tree/leaf", return = 42)]]
int nested_declared_first(void) { return inner; }
[[cccc::test(suite = "tree/leaf", return = 42, flags = "-3")]]
int nested_declared_first_flags(void) { return inner; }
[[cccc::test(return = 42)]]
int run_state_again(void) { return whole_run; }
