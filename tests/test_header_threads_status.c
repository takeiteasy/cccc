// The <threads.h> status codes are fixed values, not the host's errno codes.
#include <threads.h>

int main(void) {
    if (thrd_success != 0 || thrd_busy != 1 || thrd_error != 2 ||
        thrd_nomem != 3 || thrd_timedout != 4)
        return 1;

    mtx_t m;
    if (mtx_init(&m, mtx_plain) != thrd_success)
        return 2;
    if (mtx_lock(&m) != thrd_success)
        return 3;
    if (mtx_trylock(&m) != thrd_busy)
        return 4;
    mtx_unlock(&m);
    mtx_destroy(&m);

    mtx_t timed;
    if (mtx_init(&timed, mtx_timed) != thrd_success || mtx_lock(&timed) != thrd_success)
        return 5;
    struct timespec past = {0, 0};
    if (mtx_timedlock(&timed, &past) != thrd_timedout)
        return 6;
    return 42;
}
