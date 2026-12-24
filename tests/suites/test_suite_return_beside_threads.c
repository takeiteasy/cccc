// CCCC_NATIVE_SKIP: the threads outlive their tests, a race on real host threads
// Each test leaves threads running, which take over the VM as soon as it
// returns: the value checked must still be the one it returned.
#include <cccc/testing.h>
#include <threads.h>

typedef struct { int a, b, c; } Trio;

static int churn(void *arg) {
    for (;;)
        thrd_yield();
}

// Main yields last, so that a thread is waiting for its turn as main returns.
static void leave_threads(void) {
    for (int i = 0; i < 8; i++) {
        thrd_t t;
        thrd_create(&t, churn, 0);
        thrd_detach(t);
    }
    for (int i = 0; i < 20; i++)
        thrd_yield();
}

static int torn_down;

[[cccc::test_teardown]]
void after_each(void) { torn_down++; }

#define TESTS(n)                                                       \
    [[cccc::test(return = 42)]]                                        \
    int int_##n(void) { leave_threads(); return 42; }                  \
    [[cccc::test(return = 2.5)]]                                       \
    double double_##n(void) { leave_threads(); return 2.5; }           \
    [[cccc::test(return = (Trio){.a = 1, .b = 2, .c = 3})]]            \
    Trio struct_##n(void) { leave_threads(); return (Trio){1, 2, 3}; }

#define TEN(n) TESTS(n##0) TESTS(n##1) TESTS(n##2) TESTS(n##3) TESTS(n##4) \
               TESTS(n##5) TESTS(n##6) TESTS(n##7) TESTS(n##8) TESTS(n##9)
TEN(0) TEN(1) TEN(2)
