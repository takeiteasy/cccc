// CCCC_FLAGS: --testing --test-timeout=5
// CCCC_REJECT_STDOUT: after qsort
// CCCC_EXPECT_STDERR: ^ok 1 - exit_in_comparator
// thrd_exit inside a qsort comparator on a worker ends the worker.
#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>

static int cmp(const void *a, const void *b) {
    thrd_exit(42);
    return 0;
}

static int worker(void *arg) {
    int v[3] = {3, 1, 2};
    qsort(v, 3, sizeof v[0], cmp);
    puts("after qsort");
    return 0;
}

[[cccc::test]]
void exit_in_comparator(void) {
    thrd_t t;
    int    ret = 0;
    thrd_create(&t, worker, 0);
    thrd_join(t, &ret);
    Assert(ret == 42);
}
