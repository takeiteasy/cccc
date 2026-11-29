# Memory Opcodes

VM heap opcodes and reclamation.

## Allocation

These implement the C heap ([vm-heap.md](vm-heap.md)).

| Opcode | Arguments | Description |
|---|---|---|
| `MALC` | `REG_A0` = size | Allocate; pointer in `REG_A0` |
| `ALCA` | `REG_A0` = size | Storage for a bare `__builtin_alloca`: frame-scoped, kind `ALLOC_KIND_ALLOCA`, reclaimed only at frame exit |
| `ALCV` | `REG_A0` = size | A VLA's storage: block-scoped (C11 6.8.3), kind `ALLOC_KIND_FRAME`. Separate from `ALCA` because a block-exit reclaim must not sweep a live `alloca` from the same block. `Node.is_vla_alloca_call` (set by `new_alloca()` in `src/parse_init.c`) tells codegen which to emit |
| `ALCB` | `REG_A0` = size | A `__block` variable's heap box, kind `ALLOC_KIND_BLOCK_BOX`. Separate so reclamation can never sweep a box that `Block_copy` lets outlive its frame |
| `HMRK` | `depth` (i32) | Push a reclamation watermark `{bp, depth, heap_ptr}` at the start of a block that declares a VLA, replacing any stale entry for the same `(bp, depth)` |
| `HREL` | `depth` (i32) | Block-exit release: rewind `heap_ptr` to the mark, sweeping only `ALLOC_KIND_FRAME`. A `break`, `continue`, `goto` or `return` out of the block skips it, which only forfeits reclamation |
| `MFRE` | `REG_A0` = ptr | Free; detects double free |
| `MCPY` | dest, src, count in `REG_A0`..`REG_A2` | `memcpy` |
| `MSET` | `REG_A0` = dest, `REG_A2` = count | Zero-fill; backs `ND_MEMZERO` (pre-zero for partial initializers) |
| `REALC` | ptr, new_size | `realloc` |
| `CALC` | nmemb, size | `calloc` |
| `REALCA` | ptr, nmemb, size | `reallocarray`; on overflow returns `NULL` and leaves the original untouched |
| `MALCA` | size, alignment | `aligned_alloc`; `NULL` if the alignment is not a power of two |
| `PMEMA` | memptr, alignment, size | `posix_memalign`; status (`0`/`EINVAL`/`ENOMEM`) in `REG_A0` |

`MALC`, `ALCA`, `ALCV` and `ALCB` share one bump-allocation helper (`vm_heap_bump_alloc_ex`) and differ only in `AllocHeader.kind`. `MALCA` and `PMEMA` pad the bump pointer *before* the `AllocHeader`, so the user pointer lands aligned while everything that recovers the header with `((AllocHeader*)ptr) - 1` keeps working. Padding is never reclaimed,.

### Heap reclamation

The heap is a pure bump allocator: `heap_ptr` only advances and `MFRE` just sets `AllocHeader.freed`. `HMRK`/`HREL` (block exit) and a check in `LEV3` (frame exit) rewind it for `alloca` and VLA storage when that is provably safe.

| Topic | Rule |
|---|---|
| Gate | `vm->heap_reclaim_enabled`, computed once per top-level call as `!vm->dynobjsz_present` (and no thread has been created) |
| `DYNOBJSZ` | Resolves interior pointers through `sorted_allocs`, so a reused address would be ambiguous. It can only be found by scanning the text segment after codegen, so `HMRK`/`HREL` are always emitted and every handler rechecks the gate at run time and no-ops if false |
| Threads | `heap_marks` and `heap_owner` are per thread (swapped with `ExecState`; main is owner 0). Every allocation stamps `AllocHeader.owner`, `heap_rewind_to` treats another thread's entry as pinning, and a rewind never goes below the end of the highest kept entry. `pthread_exit` and `thrd_exit` truncate a worker's leftover marks. Contended threads reclaim only partially |
| Mechanism | `heap_rewind_to` (`src/ops.c`) scans `sorted_allocs` backward while entries sit at or above the watermark, which is exactly the suffix allocated since the mark. It stops at the first entry not sweepable by the caller (`HREL`: `ALLOC_KIND_FRAME`; `LEV3` and `longjmp`: `FRAME` and `ALLOCA`), so a `malloc` or `__block` box pins the pointer at its end for a correct partial rewind. `sorted_allocs` is truncated to match |
| `CALLT` | A tail call reuses the caller's frame and may carry a heap-resident VLA pointer as an argument, so it only drops the caller's `heap_marks` entries and never rewinds |
| `longjmp`, failed `__builtin_assert` | Both reclaim, discarding every entry for frames deeper than the target |
