// After thrd_exit in main, its tss destructors and the exit handlers still see
// main's thread-locals.
// CCCC_NATIVE_SKIP: which thread runs the exit handlers is up to the host
#include <stdlib.h>
#include <threads.h>

static _Thread_local int t = 1;
static tss_t             key;

static void key_ends(void *value) {
    if (t == 5)
        t = 6;
}

static void at_exit(void) { _Exit(t == 6 ? 42 : t); }

int main(void) {
    atexit(at_exit);
    if (tss_create(&key, key_ends) != thrd_success)
        return 2;
    tss_set(key, &key);
    t = 5;
    thrd_exit(0);
}
