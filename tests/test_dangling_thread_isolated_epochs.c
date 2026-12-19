// CCCC_FLAGS: -3
// Each thread has its own frame epochs: a worker's frames, on a stack disjoint
// from main's, must not be compared with the epochs main still has outstanding.
#include <threads.h>

static int worker(void *arg) {
    int  local            = 7;
    int *volatile escaped = &local; // the worker's own escaping local
    return *escaped;
}

int main(void) {
    // An escaping local in main, outstanding while the worker runs.
    thrd_t           t;
    thrd_t *volatile t_ptr = &t;

    if (thrd_create(t_ptr, worker, NULL) != thrd_success)
        return 1;

    int retval = 0;
    if (thrd_join(*t_ptr, &retval) != thrd_success)
        return 2;

    return retval == 7 ? 42 : 3;
}
