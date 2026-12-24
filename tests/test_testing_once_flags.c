// CCCC_NATIVE_SKIP: --testing --native takes no setup hooks
// CCCC_FLAGS: --testing
// CCCC_LEAKS_SKIP: an abandoned thread still blocked at exit keeps its host stack
// Once hooks run again around a change of flags, latest set up first.
// CCCC_EXPECT_STDOUT: 1\.\.4.# Suite: s/x.# s up.# x up.ok 1 - first.# x down.# s down.# s up.# x up.ok 2 - second.# x down.# Suite: s.ok 3 - third.# s down.# Suite: \(none\).ok 4 - fourth
// CCCC_EXPECT_STDERR: ^# setup and teardown hooks left 1 guest thread\(s\) running; stopped to recompile for a test's flags
#include <cccc/testing.h>
#include <stdio.h>
#include <threads.h>

static mtx_t lock;
static cnd_t never;
static _Atomic int waiting;

static int wait(void *arg) {
    (void)arg;
    mtx_lock(&lock);
    waiting = 1;
    for (;;)
        cnd_wait(&never, &lock);
}

[[cccc::test_setup(suite = "s", once, inherit)]]
void s_up(void) {
    puts("# s up");
    thrd_t t;
    mtx_init(&lock, mtx_plain);
    cnd_init(&never);
    thrd_create(&t, wait, NULL);
    while (!waiting)
        thrd_yield();
}
[[cccc::test_teardown(suite = "s", once, inherit)]]
void s_down(void) { puts("# s down"); }
[[cccc::test_setup(suite = "s/x", once)]]
void x_up(void) { puts("# x up"); }
[[cccc::test_teardown(suite = "s/x", once)]]
void x_down(void) { puts("# x down"); }

[[cccc::test(suite = "s/x", flags = "-3")]]
void first(void) {}
[[cccc::test(suite = "s/x")]]
void second(void) {}
[[cccc::test(suite = "s")]]
void third(void) {}
[[cccc::test]]
void fourth(void) {}
