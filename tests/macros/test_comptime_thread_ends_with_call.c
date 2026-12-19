// CCCC_FLAGS: --comptime-allow=thread
// A comptime call's threads end when it returns: one that spins and one
// blocked on a lock nobody releases do not hold up the build.
#pragma cccc comptime include <cccc/reflection.h>
#include <threads.h>

[[cccc::comptime]]
int spin(void *arg) {
    (void)arg;
    for (;;)
        thrd_yield();
}

[[cccc::comptime]]
int stuck(void *arg) {
    mtx_lock(arg);
    return 0;
}

[[cccc::comptime]]
Node *start_and_leave(void) {
    static mtx_t m;
    mtx_init(&m, mtx_plain);
    mtx_lock(&m);
    thrd_t a, b;
    thrd_create(&a, spin, NULL);
    thrd_create(&b, stuck, &m);
    thrd_detach(a);
    thrd_yield();
    return MakeIntLiteral(42);
}

int main(void) {
    return start_and_leave();
}
