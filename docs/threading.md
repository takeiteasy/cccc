# Threading

Guest threads work in the VM and in a native build, but they run differently. The
VM runs one thread at a time under a global lock. Native output runs threads in
parallel on real host threads.

```c
#include <threads.h>

static int work(void *arg) { *(int *)arg = 42; return 0; }

int main(void) {
    int out = 0;
    thrd_t t;
    thrd_create(&t, work, &out);
    thrd_join(t, NULL);
    return out;
}
```

```sh
cccc run threads.c           # VM: threads take turns
cccc threads.c               # native: threads run in parallel
```

## VM and native

| | VM | A native build, `--emit=expanded`, `--emit=lowered` |
|---|---|---|
| Execution | One thread at a time | Parallel |
| `<threads.h>` | VM wrappers over host pthreads | A shim over the host pthreads[^1] |
| [`<pthread.h>`](threading-pthread.md) | The same wrappers, on the host's own objects | The host's pthreads |
| `_Thread_local`, `__thread` | Private copy per thread | Host thread-local storage |
| `<stdatomic.h>` | Real atomic operations | Real atomic operations |
| Data races | Mostly hidden | Real |

## The global lock

The VM holds a recursive global interpreter lock (GIL) while it runs bytecode.
A thread gives the lock up only when it blocks, so threads take turns at those
points and never in the middle of an expression.[^3]

These release the lock while they wait:

| Area | Calls |
|---|---|
| Threads | `thrd_join`, `thrd_sleep`, `thrd_yield`, `pthread_join`, `sched_yield` |
| Locks | `mtx_lock`, `mtx_timedlock`, `cnd_wait`, `cnd_timedwait` and their `pthread_` counterparts |
| Host libraries | any `-l` or `dlsym` function, and any [POSIX](posix.md) call, once the program has a second thread or has passed one a [callback](ffi-callbacks.md#when-the-host-calls-back) |

### Spinning

A thread that waits in a loop without calling anything that blocks never gives
the lock up, so the thread it waits for never runs and the program hangs:

```c
while (!atomic_load(&flag)) {}               // hangs in the VM
while (!atomic_load(&flag)) thrd_yield();    // works
```

Wait with a mutex and condition variable, or call `thrd_yield()` or
`sched_yield()` in the loop.

### Threads that outlive `main`

When `main` returns, `atexit` handlers and destructors run while the remaining
threads keep taking turns: a handler that blocks lets them run. They end with
the process. Join a thread whose work has to finish.

`thrd_exit` or `pthread_exit` in `main` ends only that thread: the program waits for the others,
runs the `atexit` handlers and exits with status 0.

### Errors in a thread

A runtime error in a thread ends the whole program with status 255, even while
`main` waits or sleeps. See [where an error ends the program](safety.md#where-an-error-ends-the-program).

## Mutexes and once

`mtx_init` takes `mtx_plain`, `mtx_timed`, or either one or-ed with
`mtx_recursive`; any other value is `thrd_error`. A recursive mutex counts its
locks. `mtx_timedlock` needs `mtx_timed` and is `thrd_error` on any other
mutex. A `mtx_t` or `cnd_t` in automatic storage needs no clearing before
`mtx_init` or `cnd_init`.

`call_once` runs its function once across threads. A thread that calls it while
another is running the function waits until that call returns.

```c
static once_flag once = ONCE_FLAG_INIT;
call_once(&once, setup);   // every caller returns after setup has finished
```

## What the lock gives

- `thrd_join` waits for the thread, `cnd_wait` wakes on a signal and a
  recursive mutex counts its locks.
- `thrd_join` and `thrd_detach` return `thrd_error` for a thread that was
  already joined or detached, and for a handle `thrd_create` never gave.
- Each thread has its own stack and VM execution state.
- Atomic operations stay atomic. `atomic_fetch_add`, `atomic_load` and the rest
  are real atomic operations on both back ends, with no lock needed.
- There is no parallel speed-up. Use a native build for that.

## Thread-local storage

`_Thread_local`, `__thread` and C23 `thread_local` give each thread a private
copy that starts from the variable's initialiser. A block-scope thread-local
must be `static` or `extern`. Constructors, `main`, exit handlers and
destructors share the main thread's copy. `tss_create` keys work with destructors, which
run when a thread exits, not on a plain `return` from `main`.[^2]

## Signals

`signal` and `raise` run guest handlers on the VM. A handler runs on the thread
that raised the signal, with that signal blocked until the handler returns. The
block belongs to the thread: another thread can raise and handle the same signal
meanwhile.

## Race and deadlock checks

`-fthread-safety` reports double locks, lock-order inversions and data races
([safety-threads.md](safety-threads.md#-fthread-safety)). It reports accesses
that nothing orders, even though the VM runs only one thread at a time, but only
on the paths that ran. Build the native output with `-fsanitize=thread` to check
it with real parallelism, inside C libraries too.

## Other threading features

| Feature | Guide |
|---|---|
| `<pthread.h>`, `<sched.h>` | [threading-pthread.md](threading-pthread.md) |
| `-fthread-safety`, `-ftrap-fp-divzero` | [safety-threads.md](safety-threads.md) |
| `<threads.h>` and `<stdatomic.h>` coverage | [stdlib.md](stdlib.md) |
| `_Thread_local`, `_Atomic` coverage | [coverage.md](coverage.md) |

## Limitations

- A thread that spins without calling anything that blocks hangs in the VM; see [Spinning](#spinning).

[^1]: The host's own `<threads.h>` is never used: Darwin has none. The
    status codes are CCCC's own, the same on both back ends. `call_once` is a
    real function on both back ends. See [Serialized-output divergences](native-differences.md#behaviour-differences).
[^2]: An explicit `thrd_exit()` on the main thread does run them.
[^3]: Signal handlers run on a VM thread at a safe point in the dispatch loop.
    They never start a guest-visible thread.
