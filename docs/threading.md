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

| | VM | a native build, `--emit=expanded`, `--emit=lowered` |
|---|---|---|
| Execution | One thread at a time | Parallel |
| `<threads.h>` | VM wrappers over host pthreads | A shim over the host pthreads[^1] |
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
| Threads | `thrd_join`, `thrd_sleep`, `thrd_yield` |
| Locks | `mtx_lock`, `mtx_timedlock`, `cnd_wait`, `cnd_timedwait` |
| Host libraries | any `-l` or `dlsym` function, once the program has passed one a [callback](ffi-callbacks.md#when-the-host-calls-back) |

### Spinning

A thread that waits in a loop without calling anything that blocks never gives
the lock up, so the thread it waits for never runs and the program hangs:

```c
while (!atomic_load(&flag)) {}               // hangs in the VM
while (!atomic_load(&flag)) thrd_yield();    // works
```

Wait with a mutex and condition variable, or call `thrd_yield()` in the loop.

## Mutexes and once

`mtx_init` takes `mtx_plain`, `mtx_recursive` and `mtx_timed`, alone or or-ed
together (`mtx_plain | mtx_recursive`). A recursive mutex counts its locks;
`mtx_timedlock` needs `mtx_timed`. `call_once` runs its function once across
threads.

## What the lock gives

- `thrd_join` waits for the thread, `cnd_wait` wakes on a signal and a
  recursive mutex counts its locks.
- Each thread has its own stack and VM execution state.
- Atomic operations stay atomic. `atomic_fetch_add`, `atomic_load` and the rest
  are real atomic operations on both back ends, with no lock needed.
- There is no parallel speed-up. Use a native build for that.

## Thread-local storage

`_Thread_local`, `__thread` and C23 `thread_local` give each thread a private
copy that starts from the variable's initialiser. A block-scope thread-local
must be `static` or `extern`. `tss_create` keys work with destructors, which
run when a thread exits, not on a plain `return` from `main`.[^2]

## Race and deadlock checks

`--thread-safety` (`-T`) turns on VM diagnostics for `mtx_*` locks and shared accesses. It is off by default.

| Check | Reported as |
|---|---|
| A thread locks a non-recursive mutex it already holds | `====== DEADLOCK: double-lock detected ======` |
| Locks acquired in the opposite order to one seen before | `====== LOCK ORDER INVERSION detected ======` |
| Two threads access an address without a mutex (pointer dereference and indexed array access; globals are not tracked yet) | `====== DATA RACE DETECTED ======` |
| A cast strips `_Atomic` from a pointer | Compile-time: `warning: cast discards '_Atomic' qualifier from pointer type; non-atomic access to atomic object may cause data races` |
| A plain access to an address another thread accessed atomically, without a mutex | `====== MIXED ATOMIC/NON-ATOMIC ACCESS DETECTED ======` |

Mixed-access detection is forward-only: the atomic access must come first. `atomic_load`, `atomic_store` and the `_explicit` forms tag the address, as do `atomic_fetch_add/sub/or/xor/and` and `atomic_exchange` / `atomic_compare_exchange`.

The VM hides many races because only one thread runs at a time. Code that
passes in the VM can still race under a native build. Build the native output with
`-fsanitize=thread` to find them.

## Float division by zero

Float and double division follows IEEE-754 by default: a finite value over `0.0` gives a correctly signed infinity (and raises `FE_DIVBYZERO`), `0.0/0.0` gives NaN (and raises `FE_INVALID`). `--trap-fp-divzero` makes a zero divisor abort with the `DIVISION BY ZERO` diagnostic integer division uses.

## Other threading features

| Feature | Guide |
|---|---|
| `<threads.h>` and `<stdatomic.h>` coverage | [stdlib.md](stdlib.md) |
| `_Thread_local`, `_Atomic` coverage | [coverage.md](coverage.md) |

## Limitations

- A thread that spins without calling anything that blocks hangs in the VM; see [Spinning](#spinning).

[^1]: The host's own `<threads.h>` is never used: Darwin has none, and glibc's
    error codes differ from CCCC's. `call_once` is a real function on both back
    ends. See [Serialized-output divergences](native-differences.md#behaviour-differences).
[^2]: An explicit `thrd_exit()` on the main thread does run them.
[^3]: Signal handlers run on a VM thread at a safe point in the dispatch loop.
    They never start a guest-visible thread.
