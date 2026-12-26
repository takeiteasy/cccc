# POSIX threads

`<pthread.h>` works in the VM and in a native build. A mutex, condition variable or thread handle is the host's own object, so a program can share them with a C library.

```c
#include <pthread.h>
#include <stdio.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int total;

static void *add(void *arg) {
    pthread_mutex_lock(&lock);
    total += *(int *)arg;
    pthread_mutex_unlock(&lock);
    return NULL;
}

int main(void) {
    int       v[2] = {40, 2};
    pthread_t t[2];
    for (int i = 0; i < 2; i++)
        pthread_create(&t[i], NULL, add, &v[i]);
    for (int i = 0; i < 2; i++)
        pthread_join(t[i], NULL);
    printf("%d\n", total);
}
```

Threads take turns in the VM and run in parallel natively, as with `<threads.h>` ([threading.md](threading.md#the-global-lock)). A program may use both headers.

## What is there

| Area | Calls |
|---|---|
| Threads | `pthread_create`, `join`, `detach`, `exit`, `self`, `equal`, `setname_np`, `getname_np`, `setschedparam`, `getschedparam` |
| Thread attributes | detach state, stack and guard size, scope, scheduling |
| Mutexes | normal, recursive and error-checking; process-shared and protocol attributes |
| Condition variables | `wait`, `timedwait`, `signal`, `broadcast` |
| Read-write locks | `rdlock`, `wrlock`, `try...`, `unlock` |
| Once and keys | `pthread_once`, `pthread_key_create` with destructors |
| `<sched.h>` | `sched_yield`, `sched_get_priority_min`, `sched_get_priority_max`, `struct sched_param` |

The header declares what the host has:

| | Linux | macOS |
|---|---|---|
| `pthread_barrier_t`, `pthread_spinlock_t` | ✓ | |
| `pthread_mutex_timedlock`, `pthread_rwlock_timedrdlock`, `pthread_rwlock_timedwrlock` | ✓ | |
| `pthread_condattr_setclock` | ✓ | |
| `pthread_cond_timedwait_relative_np` | | ✓ |
| Name of the recursive initializer | `PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP` | `PTHREAD_RECURSIVE_MUTEX_INITIALIZER` |
| `pthread_setname_np` | `(thread, name)` | `(name)`, for the calling thread |

A native build on Linux needs `#define _GNU_SOURCE` before the first `#include` for the calls glibc hides behind it, such as `pthread_setname_np`.

## Ending threads

`pthread_exit` in `main` ends only that thread: the program waits for the others, runs the `atexit` handlers and exits with status 0. A `return` from `main` ends every thread.

On a thread that a C library started, `pthread_exit` ends the [callback](ffi-callbacks.md) it is called from, not the thread.

## In the VM

- **Stack size:** a thread's host stack is never smaller than the host's default, and `pthread_attr_setstack` has no effect.
- **Keys:** `pthread_key_t` values belong to the program. A C library cannot read them with its own `pthread_getspecific`.
- **Spinning:** a loop that waits without calling anything never lets another thread run. Call `sched_yield()` in it ([Spinning](threading.md#spinning)).

[`-fthread-safety`](safety-threads.md#-fthread-safety) knows these calls: it reports data races, double locks and lock-order inversions, and tells readers of a read-write lock from writers.

## Not supported

| | |
|---|---|
| `pthread_kill`, `pthread_sigmask`, `sigset_t` | No declarations yet ([#512](https://github.com/takeiteasy/cccc/issues/512)) |
| `pthread_atfork`, robust mutexes, priority ceilings, `<semaphore.h>` | Not declared |
