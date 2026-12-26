/* pthread.h - POSIX threads on the host's own objects.
 *
 * Sizes, constants and initializer values are the host's (derived when cccc is
 * built), and the members have the host's names, so a lock can be passed to a
 * C library and an initializer compiles natively against the host's header.
 * What the host lacks is not declared. */

#ifndef __PTHREAD_H
#define __PTHREAD_H

#ifdef _WIN32
#error "<pthread.h> needs a POSIX host"
#endif

#include "sched.h"

#ifdef __APPLE__

typedef struct _opaque_pthread_t *pthread_t;
typedef unsigned long             pthread_key_t;

typedef struct _opaque_pthread_attr_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_ATTR_T__ - sizeof(long)];
} pthread_attr_t;

typedef struct _opaque_pthread_mutex_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_MUTEX_T__ - sizeof(long)];
} pthread_mutex_t;

typedef struct _opaque_pthread_mutexattr_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_MUTEXATTR_T__ - sizeof(long)];
} pthread_mutexattr_t;

typedef struct _opaque_pthread_cond_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_COND_T__ - sizeof(long)];
} pthread_cond_t;

typedef struct _opaque_pthread_condattr_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_CONDATTR_T__ - sizeof(long)];
} pthread_condattr_t;

typedef struct _opaque_pthread_rwlock_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_RWLOCK_T__ - sizeof(long)];
} pthread_rwlock_t;

typedef struct _opaque_pthread_rwlockattr_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_RWLOCKATTR_T__ - sizeof(long)];
} pthread_rwlockattr_t;

typedef struct _opaque_pthread_once_t {
    long __sig;
    char __opaque[__CCCC_SIZEOF_PTHREAD_ONCE_T__ - sizeof(long)];
} pthread_once_t;

#define PTHREAD_MUTEX_INITIALIZER {__CCCC__PTHREAD_MUTEX_SIG_init__, {0}}
#define PTHREAD_ERRORCHECK_MUTEX_INITIALIZER {__CCCC__PTHREAD_ERRORCHECK_MUTEX_SIG_init__, {0}}
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER {__CCCC__PTHREAD_RECURSIVE_MUTEX_SIG_init__, {0}}
#define PTHREAD_COND_INITIALIZER {__CCCC__PTHREAD_COND_SIG_init__, {0}}
#define PTHREAD_RWLOCK_INITIALIZER {__CCCC__PTHREAD_RWLOCK_SIG_init__, {0}}
#define PTHREAD_ONCE_INIT {__CCCC__PTHREAD_ONCE_SIG_init__, {0}}

#else

typedef unsigned long pthread_t;
typedef unsigned int  pthread_key_t;
typedef int           pthread_once_t;
typedef volatile int  pthread_spinlock_t;

typedef union pthread_attr_t {
    char __size[__CCCC_SIZEOF_PTHREAD_ATTR_T__];
    long __align;
} pthread_attr_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_MUTEX_T__];
    long __align;
} pthread_mutex_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_MUTEXATTR_T__];
    int __align;
} pthread_mutexattr_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_COND_T__];
    long long __align;
} pthread_cond_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_CONDATTR_T__];
    int __align;
} pthread_condattr_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_RWLOCK_T__];
    long __align;
} pthread_rwlock_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_RWLOCKATTR_T__];
    long __align;
} pthread_rwlockattr_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_BARRIER_T__];
    long __align;
} pthread_barrier_t;

typedef union {
    char __size[__CCCC_SIZEOF_PTHREAD_BARRIERATTR_T__];
    int __align;
} pthread_barrierattr_t;

/* Byte 16 is the mutex's kind. */
#define PTHREAD_MUTEX_INITIALIZER {{0}}
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP                                 \
    {{[16] = PTHREAD_MUTEX_RECURSIVE}}
#define PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP                                \
    {{[16] = PTHREAD_MUTEX_ERRORCHECK}}
#define PTHREAD_COND_INITIALIZER   {{0}}
#define PTHREAD_RWLOCK_INITIALIZER {{0}}
#define PTHREAD_ONCE_INIT          0

#endif

#define PTHREAD_CREATE_JOINABLE __CCCC_PTHREAD_CREATE_JOINABLE__
#define PTHREAD_CANCEL_ENABLE __CCCC_PTHREAD_CANCEL_ENABLE__
#define PTHREAD_CANCEL_DISABLE __CCCC_PTHREAD_CANCEL_DISABLE__
#define PTHREAD_CANCEL_DEFERRED __CCCC_PTHREAD_CANCEL_DEFERRED__
#define PTHREAD_CANCEL_ASYNCHRONOUS __CCCC_PTHREAD_CANCEL_ASYNCHRONOUS__
#ifdef __APPLE__
#define PTHREAD_CANCELED ((void *)1)
#else
#define PTHREAD_CANCELED ((void *)-1)
#endif
#define PTHREAD_CREATE_DETACHED __CCCC_PTHREAD_CREATE_DETACHED__
#define PTHREAD_INHERIT_SCHED __CCCC_PTHREAD_INHERIT_SCHED__
#define PTHREAD_EXPLICIT_SCHED __CCCC_PTHREAD_EXPLICIT_SCHED__
#define PTHREAD_SCOPE_SYSTEM __CCCC_PTHREAD_SCOPE_SYSTEM__
#define PTHREAD_SCOPE_PROCESS __CCCC_PTHREAD_SCOPE_PROCESS__
#define PTHREAD_PROCESS_SHARED __CCCC_PTHREAD_PROCESS_SHARED__
#define PTHREAD_PROCESS_PRIVATE __CCCC_PTHREAD_PROCESS_PRIVATE__
#define PTHREAD_PRIO_NONE __CCCC_PTHREAD_PRIO_NONE__
#define PTHREAD_PRIO_INHERIT __CCCC_PTHREAD_PRIO_INHERIT__
#define PTHREAD_PRIO_PROTECT __CCCC_PTHREAD_PRIO_PROTECT__
#define PTHREAD_MUTEX_NORMAL __CCCC_PTHREAD_MUTEX_NORMAL__
#define PTHREAD_MUTEX_ERRORCHECK __CCCC_PTHREAD_MUTEX_ERRORCHECK__
#define PTHREAD_MUTEX_RECURSIVE __CCCC_PTHREAD_MUTEX_RECURSIVE__
#define PTHREAD_MUTEX_DEFAULT __CCCC_PTHREAD_MUTEX_DEFAULT__
#ifdef __CCCC_PTHREAD_BARRIER_SERIAL_THREAD__
#define PTHREAD_BARRIER_SERIAL_THREAD __CCCC_PTHREAD_BARRIER_SERIAL_THREAD__
#endif
#ifdef __CCCC_PTHREAD_KEYS_MAX__
#define PTHREAD_KEYS_MAX __CCCC_PTHREAD_KEYS_MAX__
#endif
#ifdef __CCCC_PTHREAD_DESTRUCTOR_ITERATIONS__
#define PTHREAD_DESTRUCTOR_ITERATIONS __CCCC_PTHREAD_DESTRUCTOR_ITERATIONS__
#endif
#ifdef __CCCC_PTHREAD_STACK_MIN__
#define PTHREAD_STACK_MIN __CCCC_PTHREAD_STACK_MIN__
#endif

/* ---- Threads ---- */
extern int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                          void *(*start)(void *), void *arg);
extern int pthread_join(pthread_t thread, void **result);
extern int pthread_detach(pthread_t thread);
extern void pthread_exit(void *result) __attribute__((noreturn));
extern pthread_t pthread_self(void);
extern int pthread_equal(pthread_t a, pthread_t b);
extern int pthread_getname_np(pthread_t thread, char *name, size_t size);
#ifdef __APPLE__
extern int pthread_setname_np(const char *name);
#else
extern int pthread_setname_np(pthread_t thread, const char *name);
#endif
extern int pthread_setschedparam(pthread_t thread, int policy,
                                 const struct sched_param *param);
extern int pthread_getschedparam(pthread_t thread, int *policy,
                                 struct sched_param *param);

/* ---- Cancellation ----
   A cancelled thread ends at its next cancellation point. The push and pop of
   a handler pair up in one block; a native build uses the host's own macros. */
extern int pthread_cancel(pthread_t thread);
extern void pthread_testcancel(void);
extern int pthread_setcancelstate(int state, int *old);
extern int pthread_setcanceltype(int type, int *old);
extern void __cccc_cleanup_push(void (*routine)(void *), void *arg);
extern void __cccc_cleanup_pop(int execute);
#define pthread_cleanup_push(routine, arg)                                     \
    {                                                                          \
        __cccc_cleanup_push((routine), (arg));
#define pthread_cleanup_pop(execute)                                           \
        __cccc_cleanup_pop(execute);                                           \
    }

/* A stack is never smaller than the host's default in the VM, which also
   ignores one given by address. */
extern int pthread_attr_init(pthread_attr_t *attr);
extern int pthread_attr_destroy(pthread_attr_t *attr);
extern int pthread_attr_setdetachstate(pthread_attr_t *attr, int value);
extern int pthread_attr_getdetachstate(const pthread_attr_t *attr,
                                       int *value);
extern int pthread_attr_setguardsize(pthread_attr_t *attr, size_t value);
extern int pthread_attr_getguardsize(const pthread_attr_t *attr,
                                     size_t *value);
extern int pthread_attr_setstacksize(pthread_attr_t *attr, size_t value);
extern int pthread_attr_getstacksize(const pthread_attr_t *attr,
                                     size_t *value);
extern int pthread_attr_setscope(pthread_attr_t *attr, int value);
extern int pthread_attr_getscope(const pthread_attr_t *attr,
                                 int *value);
extern int pthread_attr_setinheritsched(pthread_attr_t *attr, int value);
extern int pthread_attr_getinheritsched(const pthread_attr_t *attr,
                                        int *value);
extern int pthread_attr_setschedpolicy(pthread_attr_t *attr, int value);
extern int pthread_attr_getschedpolicy(const pthread_attr_t *attr,
                                       int *value);
extern int pthread_attr_setschedparam(pthread_attr_t           *attr,
                                      const struct sched_param *param);
extern int pthread_attr_getschedparam(const pthread_attr_t *attr,
                                      struct sched_param   *param);
extern int pthread_attr_setstack(pthread_attr_t *attr, void *addr, size_t size);
extern int pthread_attr_getstack(const pthread_attr_t *attr, void **addr,
                                 size_t *size);

/* ---- Mutexes ---- */
extern int pthread_mutex_init(pthread_mutex_t           *mutex,
                              const pthread_mutexattr_t *attr);
extern int pthread_mutex_destroy(pthread_mutex_t *mutex);
extern int pthread_mutex_lock(pthread_mutex_t *mutex);
extern int pthread_mutex_trylock(pthread_mutex_t *mutex);
extern int pthread_mutex_unlock(pthread_mutex_t *mutex);
#ifndef __APPLE__
extern int pthread_mutex_timedlock(pthread_mutex_t       *mutex,
                                   const struct timespec *deadline);
#endif
extern int pthread_mutexattr_init(pthread_mutexattr_t *attr);
extern int pthread_mutexattr_destroy(pthread_mutexattr_t *attr);
extern int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int value);
extern int pthread_mutexattr_gettype(const pthread_mutexattr_t *attr,
                                     int *value);
extern int pthread_mutexattr_setpshared(pthread_mutexattr_t *attr, int value);
extern int pthread_mutexattr_getpshared(const pthread_mutexattr_t *attr,
                                        int *value);
extern int pthread_mutexattr_setprotocol(pthread_mutexattr_t *attr, int value);
extern int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *attr,
                                         int *value);

/* ---- Condition variables ---- */
extern int pthread_cond_init(pthread_cond_t           *cond,
                             const pthread_condattr_t *attr);
extern int pthread_cond_destroy(pthread_cond_t *cond);
extern int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex);
extern int pthread_cond_timedwait(pthread_cond_t        *cond,
                                  pthread_mutex_t       *mutex,
                                  const struct timespec *deadline);
extern int pthread_cond_signal(pthread_cond_t *cond);
extern int pthread_cond_broadcast(pthread_cond_t *cond);
extern int pthread_condattr_init(pthread_condattr_t *attr);
extern int pthread_condattr_destroy(pthread_condattr_t *attr);
extern int pthread_condattr_setpshared(pthread_condattr_t *attr, int value);
extern int pthread_condattr_getpshared(const pthread_condattr_t *attr,
                                       int *value);
#ifdef __APPLE__
extern int pthread_cond_timedwait_relative_np(pthread_cond_t        *cond,
                                              pthread_mutex_t       *mutex,
                                              const struct timespec *wait);
#else
extern int pthread_condattr_setclock(pthread_condattr_t *attr, clockid_t value);
extern int pthread_condattr_getclock(const pthread_condattr_t *attr,
                                     clockid_t *value);
#endif

/* ---- Read-write locks ---- */
extern int pthread_rwlock_init(pthread_rwlock_t           *lock,
                               const pthread_rwlockattr_t *attr);
extern int pthread_rwlock_destroy(pthread_rwlock_t *lock);
extern int pthread_rwlock_rdlock(pthread_rwlock_t *lock);
extern int pthread_rwlock_tryrdlock(pthread_rwlock_t *lock);
extern int pthread_rwlock_wrlock(pthread_rwlock_t *lock);
extern int pthread_rwlock_trywrlock(pthread_rwlock_t *lock);
extern int pthread_rwlock_unlock(pthread_rwlock_t *lock);
#ifndef __APPLE__
extern int pthread_rwlock_timedrdlock(pthread_rwlock_t      *lock,
                                      const struct timespec *deadline);
extern int pthread_rwlock_timedwrlock(pthread_rwlock_t      *lock,
                                      const struct timespec *deadline);
#endif
extern int pthread_rwlockattr_init(pthread_rwlockattr_t *attr);
extern int pthread_rwlockattr_destroy(pthread_rwlockattr_t *attr);
extern int pthread_rwlockattr_setpshared(pthread_rwlockattr_t *attr, int value);
extern int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t *attr,
                                         int *value);

/* ---- Once and thread-specific data ---- */
extern int pthread_once(pthread_once_t *once, void (*init)(void));
extern int pthread_key_create(pthread_key_t *key, void (*destructor)(void *));
extern int pthread_key_delete(pthread_key_t key);
extern void *pthread_getspecific(pthread_key_t key);
extern int pthread_setspecific(pthread_key_t key, const void *value);

#ifndef __APPLE__
/* ---- Barriers and spinlocks ---- */
extern int pthread_barrier_init(pthread_barrier_t           *barrier,
                                const pthread_barrierattr_t *attr,
                                unsigned                     count);
extern int pthread_barrier_destroy(pthread_barrier_t *barrier);
extern int pthread_barrier_wait(pthread_barrier_t *barrier);
extern int pthread_barrierattr_init(pthread_barrierattr_t *attr);
extern int pthread_barrierattr_destroy(pthread_barrierattr_t *attr);
extern int pthread_barrierattr_setpshared(pthread_barrierattr_t *attr,
                                          int value);
extern int pthread_barrierattr_getpshared(const pthread_barrierattr_t *attr,
                                          int *value);
extern int pthread_spin_init(pthread_spinlock_t *lock, int pshared);
extern int pthread_spin_destroy(pthread_spinlock_t *lock);
extern int pthread_spin_lock(pthread_spinlock_t *lock);
extern int pthread_spin_trylock(pthread_spinlock_t *lock);
extern int pthread_spin_unlock(pthread_spinlock_t *lock);
#endif

#endif /* __PTHREAD_H */
