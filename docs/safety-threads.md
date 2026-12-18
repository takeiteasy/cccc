# Threads and Floating-Point Traps

Safety with threads, `-fthread-safety` diagnostics and `-ftrap-fp-divzero`.

## Threads

The VM runs one guest thread at a time under a global lock ([threading.md](threading.md)).

| Feature | Behaviour |
|---|---|
| Stack canaries | Each thread has its own stack, so canary slots are isolated |
| Dangling-pointer and CFI bookkeeping | Per thread. A pointer escaping across threads (a worker's local address used by another thread after the worker exits) is not detected |
| Heap checks | Shared: a block freed by one thread is a freed block to every thread |

## `-fthread-safety`

Off by default and not part of any level.

| Check | Reported as |
|---|---|
| A thread locks a non-recursive mutex it already holds (`mtx_lock` then returns `thrd_error`) | `DEADLOCK: double-lock detected` |
| Locks acquired in the opposite order to one seen before | `LOCK ORDER INVERSION detected` |
| Two threads access an address without a mutex | `DATA RACE DETECTED` |
| A plain access to an address another thread accessed atomically, without a mutex | `MIXED ATOMIC/NON-ATOMIC ACCESS DETECTED` |
| A cast strips `_Atomic` from a pointer | A compile-time warning |

Mixed-access detection is forward-only: the atomic access must come first.

## Floating-point traps

Float division follows IEEE 754: a finite value over `0.0` is an infinity and `0.0/0.0` is NaN, neither undefined behaviour, so no level traps them. `-ftrap-fp-divzero` aborts on a zero divisor with the `DIVISION BY ZERO` report.
