# Threads and Floating-Point Traps

Safety with threads, `-fthread-safety` diagnostics and `-ftrap-fp-divzero`.

## Threads

The VM runs one guest thread at a time under a global lock ([threading.md](threading.md)).

| Feature | Behaviour |
|---|---|
| Stack canaries | Each thread has its own stack, so canary slots are isolated |
| Dangling-pointer and stack-canary bookkeeping | Per thread. A pointer escaping across threads (a worker's local address used by another thread after the worker exits) is not detected |
| Heap checks | Shared: a block freed by one thread is a freed block to every thread |

## `-fthread-safety`

Off by default and not part of any level.

| Check | Reported as |
|---|---|
| A thread locks a non-recursive mutex it already holds (`mtx_lock` then returns `thrd_error`, `pthread_mutex_lock` `EDEADLK`) | `DEADLOCK: double-lock detected` |
| Locks acquired in the opposite order to one seen before | `LOCK ORDER INVERSION detected` |
| Two threads access the same memory, at least one writes, and nothing [orders](#what-orders-two-accesses) them | `DATA RACE DETECTED` |
| The same, when only one of the accesses is atomic | `MIXED ATOMIC/NON-ATOMIC ACCESS DETECTED` |
| A cast strips `_Atomic` from a pointer | A compile-time warning |

A race report names both places, once for each pair of lines:

```
====== DATA RACE DETECTED ======
write at race.c:9 by thread 1
read at race.c:14 by main
Nothing orders these accesses (address 0x11a600058)
================================
```

Threads are numbered in the order they start. The program keeps running.

### What orders two accesses

| First | Then |
|---|---|
| Anything before `thrd_create` or `pthread_create` | The new thread |
| Anything the thread did, `tss_create` and key destructors included | After the join returns |
| Anything before a mutex unlock | After the next lock of the same mutex, condition waits included |
| Anything before a read-write lock's write unlock | After the next lock of either kind |
| Anything before its read unlock | After the next write lock; readers do not order each other |
| The function `call_once` or `pthread_once` runs | After any call with that flag returns |
| Anything before an atomic store | After an atomic load that sees it |
| Anything before a [POSIX](posix.md) or `-l` library call | After such a call in another thread[^host] |

Two threads that hold different mutexes, or where only one takes the mutex, are
not ordered. Neither is waiting with `thrd_sleep`.

An atomic orders other data as its memory order says: a store with
`memory_order_release` or stronger, a load with `memory_order_acquire` or
stronger. A `memory_order_relaxed` access orders nothing, unless an
`atomic_thread_fence` makes up for it:

```c
data = 42;
atomic_store_explicit(&ready, 1, memory_order_relaxed);   // data is not published
atomic_store_explicit(&ready, 1, memory_order_release);   // data is published
```

An order that is not a constant expression counts as `memory_order_seq_cst`.

### Atomic objects

Naming an `_Atomic` object of any type, structs included, is an atomic access,
so `n = 1`, `n++` and `if (n)` are never reported. Reaching it through a pointer cast to a plain type is not:

```c
_Atomic int n;
n = 1;                 // atomic
int *p = (int *)&n;    // warning: cast discards '_Atomic'
*p = 2;                // MIXED ATOMIC/NON-ATOMIC, if another thread uses n
```

### What is checked

Loads and stores of every type, whole-struct copies, and what these library
calls read and write: `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`,
`strcpy`, `strncpy`, `strcat`, `strncat`, `strcmp`, `strncmp`, `strchr` and
`strrchr`.

### Limitations

- Memory that other library calls touch, such as `snprintf`, `fread` or
  `qsort`, is not checked.
- Only accesses that ran are seen. A race on a path the program did not take is
  not reported.
- The last four different accesses to each 8 bytes are kept, so a race with an
  older one can be missed.

## Floating-point traps

Float division follows IEEE 754: a finite value over `0.0` is an infinity and `0.0/0.0` is NaN, neither undefined behaviour, so no level traps them. `-ftrap-fp-divzero` aborts on a zero divisor with the `DIVISION BY ZERO` report.

[^host]: The checker cannot see what a host function waits for, such as a pipe
    or a library's own lock, so it assumes the call orders the threads. This can
    hide a race but never reports one that is not there. `printf`, `malloc` and
    the rest of the C library do not count.
