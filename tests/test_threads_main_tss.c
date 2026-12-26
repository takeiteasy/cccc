// After thrd_exit in main, its tss destructors run on main's own stack and
// thread-locals while the other threads are still going.
#include <stdatomic.h>
#include <stdlib.h>
#include <threads.h>

static _Thread_local int mine = 5;
static atomic_int        done, running;

static int worker(void *arg) {
    volatile int local[64];
    for (int i = 0; i < 64; i++)
        local[i] = 77;
    mine = 6;
    running++;
    while (done < 8) {
        thrd_yield();
        for (int i = 0; i < 64; i++)
            if (local[i] != 77)
                _Exit(13);
        if (mine != 6)
            _Exit(14);
    }
    return 0;
}

static int deep(int n) {
    volatile int fill[32];
    for (int i = 0; i < 32; i++)
        fill[i] = n;
    return n ? deep(n - 1) + fill[5] - n : 0;
}

static void tss_done(void *p) {
    if (mine != 5 || deep(50))
        _Exit(15);
    thrd_yield();
    if (mine != 5 || deep(50))
        _Exit(16);
    free(p);
    done++;
}

static void at_exit(void) { _Exit(done == 8 ? 42 : 17); }

int main(void) {
    atexit(at_exit);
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
    while (running < 4)
        thrd_yield();
    thrd_exit(0);
}
