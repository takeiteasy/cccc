// CCCC_NATIVE_SKIP: exiting while detached threads run is a race on real host threads
// Exit handlers run on main's own stack and thread-locals while the program's
// detached threads are still going.
#include <stdlib.h>
#include <threads.h>

static _Thread_local int mine = 5;

static int worker(void *arg) {
    volatile int local[64];
    for (int i = 0; i < 64; i++)
        local[i] = 77;
    mine = 6;
    for (;;) {
        thrd_yield();
        for (int i = 0; i < 64; i++)
            if (local[i] != 77)
                _Exit(13);
        if (mine != 6)
            _Exit(14);
    }
}

static int deep(int n) {
    volatile int fill[32];
    for (int i = 0; i < 32; i++)
        fill[i] = n;
    return n ? deep(n - 1) + fill[5] - n : 0;
}

static void handler(void) {
    if (mine != 5)
        _Exit(15);
    if (deep(50))
        _Exit(16);
    mine = 8;
    thrd_yield();
    if (mine != 8 || deep(50))
        _Exit(17);
}

static void tss_done(void *p) {
    handler();
    free(p);
}

static int runs;
static void at_exit(void) {
    handler();
    runs++;
}

[[gnu::destructor]] static void last(void) {
    handler();
    _Exit(runs == 24 ? 42 : 18);
}

int main(void) {
    for (int i = 0; i < 24; i++) {
        atexit(at_exit);
        atexit(thrd_yield); // a host function as the handler
    }
    for (int i = 0; i < 16; i++) {
        tss_t key;
        if (tss_create(&key, i % 2 ? tss_done : free) != thrd_success)
            return 1;
        tss_set(key, malloc(8));
    }
    for (int i = 0; i < 4; i++) {
        thrd_t t;
        if (thrd_create(&t, worker, 0) != thrd_success || thrd_detach(t) != thrd_success)
            return 2;
    }
    struct timespec ms = {0, 2000000};
    thrd_sleep(&ms, 0);
    thrd_exit(0);
}
