#ifndef __THREADS_H
#define __THREADS_H

#ifdef _WIN32
#error "<threads.h> is only available on POSIX targets in CCCC"
#endif

#include "time.h"
#include <errno.h>

/* A thread handle: the VM's thread record. */
typedef void *thrd_t;

typedef unsigned int tss_t;
typedef void (*tss_dtor_t)(void *);

#define TSS_DTOR_ITERATIONS 4

/* The host mutex and condition variable are made on first use; __type holds
   the mtx_init flags. */
typedef struct {
    void *__handle;
    long  __state;
    int   __type;
} mtx_t;

typedef struct {
    void *__handle;
    long  __state;
} cnd_t;

typedef int (*thrd_start_t)(void *);

/* mtx_init takes one of mtx_plain, mtx_timed, mtx_plain | mtx_recursive and
   mtx_timed | mtx_recursive; mtx_timedlock needs mtx_timed. */
enum {
    mtx_plain     = 0,
    mtx_recursive = 1,
    mtx_timed     = 2,
};

enum {
    thrd_success  = 0,
    thrd_error    = 1,
    thrd_timedout = ETIMEDOUT,
    thrd_busy     = EBUSY,
    thrd_nomem    = ENOMEM,
};

/* once_flag and call_once go by private names because glibc's <stdlib.h>
   declares a different once_flag and call_once under C11. A native build
   drops these three defines from the directives it replays
   (line_is_threads_h_private_alias_directive), so never #undef them here: the
   undef would also apply to the guest's own later uses. */
typedef _Atomic int __cccc_once_flag;
#define once_flag      __cccc_once_flag
#define ONCE_FLAG_INIT 0
#define call_once      __cccc_call_once

void __cccc_call_once(once_flag *flag, void (*func)(void));

/* ---- Thread lifecycle ---- */
int thrd_create(thrd_t *thr, thrd_start_t func, void *arg);
int thrd_join(thrd_t thr, int *res);
void thrd_exit(int res);
int thrd_detach(thrd_t thr);
void thrd_yield(void);
int thrd_sleep(const struct timespec *duration, struct timespec *remaining);
thrd_t thrd_current(void);
int thrd_equal(thrd_t a, thrd_t b);

/* ---- Mutex ---- */
int mtx_init(mtx_t *mtx, int type);
int mtx_lock(mtx_t *mtx);
int mtx_trylock(mtx_t *mtx);
int mtx_timedlock(mtx_t *mtx, const struct timespec *ts);
int mtx_unlock(mtx_t *mtx);
void mtx_destroy(mtx_t *mtx);

/* ---- Condition variable ---- */
int cnd_init(cnd_t *cond);
int cnd_wait(cnd_t *cond, mtx_t *mtx);
int cnd_signal(cnd_t *cond);
int cnd_broadcast(cnd_t *cond);
int cnd_timedwait(cnd_t *cond, mtx_t *mtx, const struct timespec *ts);
void cnd_destroy(cnd_t *cond);

/* ---- Thread-specific storage ---- */
int tss_create(tss_t *key, tss_dtor_t dtor);
void *tss_get(tss_t key);
int tss_set(tss_t key, void *val);
void tss_delete(tss_t key);

#endif
