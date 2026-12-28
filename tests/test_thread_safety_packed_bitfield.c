// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// CCCC_FLAGS: -fthread-safety
// Adjacent bit-fields of a packed struct are one memory location, even where
// they share no byte. Those after an ordinary member are another.
// CCCC_EXPECT_STDERR: DATA RACE DETECTED ======
// CCCC_EXPECT_STDERR: ^write at .*_bitfield\.c:23 by thread 1$
// CCCC_EXPECT_STDERR: ^write at .*_bitfield\.c:34 by main$
// CCCC_REJECT_STDERR: DATA RACE([[:space:]]|.)*DATA RACE
#include <stdatomic.h>
#include <threads.h>

static struct __attribute__((packed)) {
    int  a : 5;
    int  b : 30;
    int  last : 9;
    char c;
    int  d : 9;
} s;
static _Atomic int ready;

static int set(void *arg) {
    (void)arg;
    s.a = 1;
    atomic_store_explicit(&ready, 1, memory_order_relaxed);
    return 0;
}

int main(void) {
    thrd_t t;
    thrd_create(&t, set, 0);
    while (!atomic_load_explicit(&ready, memory_order_relaxed))
        thrd_yield();
    s.d    = 2;
    s.last = 3;
    s.c    = 4;
    thrd_join(t, 0);
    return s.a == 1 && s.d == 2 && s.last == 3 && s.c == 4 ? 42 : 1;
}
