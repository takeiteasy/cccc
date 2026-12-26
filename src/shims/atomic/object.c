/* Exchange and compare-exchange on objects of any type. On a declared _Atomic
   one, clang needs its __c11_atomic_* builtins, which gcc does not have. */
#ifdef __clang__
#define __CCCC_ATOMIC_EXCHANGE(p, v, o, mo) \
    ((void)(*(o) = __c11_atomic_exchange(p, *(v), mo)))
#define __CCCC_ATOMIC_CAS_DECLARED(p, e, v, weak, ok, fail) \
    __c11_atomic_compare_exchange_strong(p, e, *(v), ok, fail)
#else
#define __CCCC_ATOMIC_EXCHANGE(p, v, o, mo) __atomic_exchange(p, v, o, mo)
#define __CCCC_ATOMIC_CAS_DECLARED(p, e, v, weak, ok, fail) \
    __atomic_compare_exchange(p, e, v, weak, ok, fail)
#endif
#if defined(__clang__) && defined(__x86_64__)
/* clang leaves *e as it was when a long double compare-exchange fails, so a
   retry loop would never end. Its 16 bytes go through an integer instead. */
static __attribute__((unused)) _Bool
__cccc_atomic_cas_ld(volatile void *p, void *e, const void *v) {
    __int128 seen, want;
    __builtin_memcpy(&seen, e, 16);
    __builtin_memcpy(&want, v, 16);
    _Bool ok = __c11_atomic_compare_exchange_strong(
        (volatile _Atomic(__int128) *)p, &seen, want, __ATOMIC_SEQ_CST,
        __ATOMIC_SEQ_CST);
    if (!ok)
        __builtin_memcpy(e, &seen, 16);
    return ok;
}
#define __CCCC_ATOMIC_CAS(p, e, v, weak, ok, fail) \
    _Generic(*(v), \
        long double: __cccc_atomic_cas_ld((volatile void *)(p), (void *)(e), v), \
        default: __CCCC_ATOMIC_CAS_DECLARED(p, e, v, weak, ok, fail))
#define __CCCC_ATOMIC_CAS_PLAIN(p, e, v, weak, ok, fail) \
    _Generic(*(v), \
        long double: __cccc_atomic_cas_ld((volatile void *)(p), (void *)(e), v), \
        default: __atomic_compare_exchange(p, e, v, weak, ok, fail))
#else
#define __CCCC_ATOMIC_CAS __CCCC_ATOMIC_CAS_DECLARED
#define __CCCC_ATOMIC_CAS_PLAIN __atomic_compare_exchange
#endif
