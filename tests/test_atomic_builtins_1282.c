// Expected return: 42
// The GCC/Clang __atomic_* builtins <stdatomic.h> is built on: the _n forms
// alias the ND_ALOAD/ND_ASTORE/ND_EXCH/ND_CAS/ND_FENCE nodes,
// __atomic_fetch_* is a CAS retry loop, and both fences are accepted. Every
// memory-order argument is accepted and discarded (every operation here is
// unconditionally seq_cst).
int main(void) {
    int x   = 5;
    int old = __atomic_load_n(&x, __ATOMIC_SEQ_CST);
    if (old != 5)
        return 1;
    __atomic_store_n(&x, 10, __ATOMIC_SEQ_CST);
    if (x != 10)
        return 2;
    int prev = __atomic_exchange_n(&x, 20, __ATOMIC_SEQ_CST);
    if (prev != 10 || x != 20)
        return 3;
    int expected = 20;
    int ok = __atomic_compare_exchange_n(&x, &expected, 30, 0, __ATOMIC_SEQ_CST,
                                         __ATOMIC_SEQ_CST);
    if (!ok || x != 30)
        return 4;
    ok = __atomic_compare_exchange_n(&x, &expected, 99, 0, __ATOMIC_SEQ_CST,
                                     __ATOMIC_SEQ_CST);
    if (ok || expected != 30)
        return 5;

    int z  = 100;
    int fo = __atomic_fetch_add(&z, 5, __ATOMIC_SEQ_CST);
    if (fo != 100 || z != 105)
        return 10;
    __atomic_fetch_sub(&z, 5, __ATOMIC_SEQ_CST);
    if (z != 100)
        return 12;
    __atomic_fetch_and(&z, 0xF0, __ATOMIC_SEQ_CST);
    if (z != (100 & 0xF0))
        return 13;
    z = 5;
    __atomic_fetch_or(&z, 2, __ATOMIC_SEQ_CST);
    if (z != 7)
        return 14;
    __atomic_fetch_xor(&z, 3, __ATOMIC_SEQ_CST);
    if (z != 4)
        return 15;

    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_signal_fence(__ATOMIC_ACQUIRE);

    return 42;
}
