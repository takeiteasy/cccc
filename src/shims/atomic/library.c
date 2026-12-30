/* The library functions behind the generic __atomic_* builtins. */
#define __CCCC_ATOMIC_NAME2(prefix, name) #prefix name
#define __CCCC_ATOMIC_NAME(prefix, name) __CCCC_ATOMIC_NAME2(prefix, name)
#define __CCCC_ATOMIC_LIBRARY(name) \
    __asm__(__CCCC_ATOMIC_NAME(__USER_LABEL_PREFIX__, name))
extern void __cccc_atomic_load(__SIZE_TYPE__, const volatile void *, void *, int)
    __CCCC_ATOMIC_LIBRARY("__atomic_load");
extern void __cccc_atomic_store(__SIZE_TYPE__, volatile void *, void *, int)
    __CCCC_ATOMIC_LIBRARY("__atomic_store");
extern void __cccc_atomic_exchange(__SIZE_TYPE__, volatile void *, void *,
                                   void *, int)
    __CCCC_ATOMIC_LIBRARY("__atomic_exchange");
extern _Bool __cccc_atomic_compare_exchange(__SIZE_TYPE__, volatile void *,
                                            void *, void *, int, int)
    __CCCC_ATOMIC_LIBRARY("__atomic_compare_exchange");
