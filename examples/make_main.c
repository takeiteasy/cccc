#include <stdio.h>
#include <threads.h>

#include "make_worker.h"

int main(void) {
    mtx_t lock;
    mtx_init(&lock, mtx_plain);
    mtx_lock(&lock);
    int result = run_worker(40);
    mtx_unlock(&lock);
    mtx_destroy(&lock);
    printf("result: %d\n", result);
    return result;
}
