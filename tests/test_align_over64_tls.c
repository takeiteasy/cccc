// Expected return: 42
// A thread-local aligned beyond 64 bytes is placed at its alignment in the
// main thread and in a spawned one.
// CCCC_NATIVE_SKIP: the host linker does not honour a thread-local alignment above 16 on macOS
#include <stdint.h>
#include <threads.h>

_Thread_local _Alignas(256) int  t256;
_Thread_local _Alignas(4096) char tpage;

static int bad(const void *p, unsigned long n) {
    return (uintptr_t)p % n != 0;
}

static int worker(void *arg) {
    (void)arg;
    return bad(&t256, 256) + bad(&tpage, 4096);
}

int main(void) {
    thrd_t t;
    int    rc = 9;
    thrd_create(&t, worker, 0);
    thrd_join(t, &rc);
    int r = rc + bad(&t256, 256) + bad(&tpage, 4096);
    return r ? 20 + r : 42;
}
