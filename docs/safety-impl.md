# Safety Implementation Notes

Contributor notes behind the [safety](safety.md) guides.

## Dangling pointers

Enforced in `CHKP3`, the gate before every dereference under `--pointer-checks` and `-3`. All layers run at dereference time; escape analysis only prunes redundant recording.

1. **Range.** The VM stack grows down, so live locals sit at `>= vm->sp`. An address in the stack reservation below `sp` belongs to a returned frame.
2. **Frame epoch.** `ENT3` gives each activation a monotonic epoch. `LEA3` tags `&local` with the current epoch in `stack_ptr_epochs`, the stack analogue of the heap's `ptr_tags`. A tag whose epoch is absent from `live_epochs` is dangling even when the address is above `sp` again. Because stack addresses are reused, a dead exact tag does not conclude dangling by itself: it falls through to layer 3, which reports only if no live interval covers the address.
3. **Interior intervals.** `&arr[i]` with a runtime `i` is a base `LEA3` plus a runtime `ADD`, so only the base is tagged. `STKTAG` after the base `LEA3` of an escaping array/struct local (and of every `vector_size` local, since element access re-derives its address) retains `[base, base+size)` with the frame's epoch in `vm->stack_intervals`. Intervals are kept rather than pruned on frame death, because dead and live extents can share addresses. `CHKP3` prefers the max-epoch *live* containing interval and falls back to the max-epoch dead one. Epoch order alone is unsound: an unrelated dead sibling can have a higher epoch than a live frame at the same addresses.

**Local aggregate access skips `CHKP3`.** A local struct's member access lowers through `gen_addr()` like a pointer dereference and could hit a stale tag left by a returned sibling. `addr_is_local_frame` (`src/codegen_addr.c`) recognises addresses built purely from the current function's bp-relative local offsets, with no pointer value load (captured variable, static-link chain, by-pointer aggregate parameter, `__block` wrapper, real dereference), and skips the check. A real dereference always bottoms out in a dereference and stays checked. Array and vector indexing and stack-spilled `va_arg` slots do not qualify, which is why layer 2 falls through to layer 3.

**Pruned recording.** `mark_addr_escapes` (`src/parse_analysis.c`) sets `Obj.addr_escapes` when a local's address (or an owned array or struct, interior-aware, or pointer arithmetic on its base) is a call argument, a `return` operand or stored to a pointer or aggregate lvalue. `++`, `--` and compound assignment on a plain local, a member or an element are not escapes. `LEA3_NO_RECORD` makes `op_LEA3_fn` skip the `stack_ptr_epochs` write for unmarked addresses. Unmarked defaults to recording, so an unrecognised pattern costs a hashmap entry and never a missed catch.

**Lazy per-function push.** `ENT3` pushes an epoch only when the body emits `STKTAG` or a recorded `LEA3`. `LEV3` and `CALLT` retire an epoch only when the top entry's saved `bp` matches the unwinding frame, so no per-frame flag is needed. Sparing use of `__builtin_dynamic_object_size` costs only the functions on the path to its buffer.

An earlier scope-exit check tracked every `&local` with a `MARKA` opcode and aborted at function exit, which confused "address taken" with "escaped" and flagged benign code. It was removed.

## Type shadow

- A byte-granular shadow keyed by `(char*)ptr - vm->heap_seg`; `CHKT3` checks, stamps and clears. Allocations resolve through `vm->sorted_allocs`, the same binary search as `--bounds-checks`, so interior pointers work.
- Globals need no lifetime tracking, since `data_seg` is never reused; only the struct-return buffer pool is cleared on each hand-out. The stack is excluded because slot reuse would need liveness tracking to avoid the false positives that the dangling-pointer bookkeeping exists to prevent.
- The VM has no optimiser, so every dereference takes the ordinary `emit_load`/`emit_store` path and its `CHKT3`.
- **Host-call backstop.** Indirect calls (function pointer, `dlsym`) are covered too. `ffi_shadow_clear_extent` (`src/ops.c`) clears a heap address by allocation extent and a data-segment address from the pointer to the end of the segment. Classification tiers only ever reduce clearing relative to an unclassified name: read-only (no clear), bounded-write (clear the statically known extent through the receiving argument; other pointer arguments get the default clear unless the rule marks them read-only, as for `strto*` `nptr`), and the printf family (read-only except the output buffer, falling back to the default when the format is unreadable, non-literal, truncated or contains `%n`). Format strings are read directly from the guest pointer.
- **`qsort`.** It only permutes whole elements, so a uniform shadow pattern survives. The check runs before and, unconditionally, after the host call, because the comparator is guest code whose stores can stamp a stale position even on an already-cleared range. A non-uniform range clears exactly `[base, base+nmemb*size)`. `bsearch` writes nothing and is read-only.
- **Sparse page table.** Shadow pages (64 KiB) are allocated on first stamp and freed when a single clear zeroes one. Pages reaching zero through several partial clears are queued for an amortized sweep, rate-limited by the VM cycle counter. A missing page already means "no effective type", so freeing is unobservable. `--vm-profile` reports `shadow_sweeps`, `shadow_pages_swept` and `shadow_pages_live`.

## Uninitialized detection

`MARKI` marks a variable initialized after assignment and `CHKI` validates before a read, keyed by BP address plus offset. A scalar local with `Obj.addr_taken`, `is_captured` or `is_block_var` is exempt.

## Bounds checks

- `CHKB`/`CHKBN` validate a pointer value as `p + n` / `p - n` forms it and allow one-past-the-end, since `a[i]` desugars to `*(a+i)` and `CHKD` is the real dereference check. A pointer difference is a raw ptr-ptr subtraction, not a scaled offset, so it is not checked.
- `CHKD` precedes every load, store, struct/union copy and vector access. For `ALDR`/`ASTR`/`AXCHG`/`ACAS` it is a standalone instruction emitted ahead, which avoids the register-aliasing hazard in the atomics' operand words; `ACAS` gets two (a failed compare-exchange reads and writes through `expected`). Emission is unconditional under `CCCC_BOUNDS_CHECKS`: these addresses are pointer-valued expressions, so the `addr_is_local_frame` classifier would never apply.
- Interior pointers resolve through `vm->sorted_allocs`; a negative offset is rejected only once it steps before the resolved allocation's start.
- Two lookups per scalar heap access (`CHKB` and `CHKD`), on top of `CHKP3`'s own.
