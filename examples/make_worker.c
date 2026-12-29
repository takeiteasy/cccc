#include <threads.h>

#include "make_worker.h"

static int add_two(void *arg) {
    *(int *)arg += 2;
    return 0;
}

int run_worker(int start) {
    thrd_t thread;
    int    value = start;
    thrd_create(&thread, add_two, &value);
    thrd_join(thread, nullptr);
    return value;
}
