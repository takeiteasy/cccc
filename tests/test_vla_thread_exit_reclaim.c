// CCCC_NATIVE_SKIP: checks the VM heap allocator
// A worker leaving through thrd_exit from inside a VLA-holding callee skips
// its frames' exits; its VLA storage is still reclaimed when the thread ends,
// so main's next VLA lands where its pre-thread one did.
#include <threads.h>

static void leave_with_vla(int k) {
    int u[k];
    u[0] = k;
    thrd_exit(u[0]);
}

static int worker(void *arg) {
    leave_with_vla((int)(long)arg);
    return 0;
}

static long long vla_addr(int k) {
    int u[k];
    u[0] = k;
    return (long long)&u[0];
}

int main(void) {
    long long before = vla_addr(4);
    thrd_t    t;
    int       ret = 0;
    if (thrd_create(&t, worker, (void *)64L) != thrd_success)
        return 1;
    thrd_join(t, &ret);
    if (ret != 64)
        return 2;
    return vla_addr(4) == before ? 42 : 3;
}
// Expected return: 42
