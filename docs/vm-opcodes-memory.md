# Memory Opcodes

VM heap opcodes and automatic-storage reclamation.

## Allocation

These implement the C heap ([vm-heap.md](vm-heap.md)).

| Opcode | Arguments | Description |
|---|---|---|
| `MALC` | `REG_A0` = size | Allocate; pointer in `REG_A0` |
| `ALCA` | `REG_A0` = size | Storage for a bare `__builtin_alloca`: frame-scoped, kind `ALLOC_KIND_ALLOCA`, freed only at frame exit |
| `ALCAA` | size, alignment in bits | `ALCA` with a caller-chosen alignment, for `__builtin_alloca_with_align` |
| `ALCV` | `REG_A0` = size | A VLA's storage: block-scoped (C11 6.8.3), kind `ALLOC_KIND_FRAME`. Separate from `ALCA` because a block-exit reclaim must not sweep a live `alloca` from the same block. `Node.is_vla_alloca_call` (set by `new_alloca()` in `src/core/parse_init.c`) tells codegen which to emit |
| `ALCB` | `REG_A0` = size | A `__block` variable's heap box, kind `ALLOC_KIND_BLOCK_BOX`. Separate so a frame or block exit never frees a box that `Block_copy` lets outlive its frame |
| `HMRK` | `depth` (i32) | Before each VLA allocation: release as `HREL` does, then push the mark `{bp, depth, live alloca/VLA count}`. `depth` counts the VLAs in scope |
| `HREL` | `depth` (i32) | At the end of a block that declares a VLA: drop the frame's marks at `depth` or deeper and free the VLA blocks allocated since the oldest, only `ALLOC_KIND_FRAME`. A jump out of the block skips it; the next VLA declaration or the return frees the storage |
| `MFRE` | `REG_A0` = ptr | Free; reports a double free, or a pointer that does not start a block |
| `MCPY` | dest, src, count in `REG_A0`..`REG_A2` | `memcpy` |
| `MSET` | `REG_A0` = dest, `REG_A2` = count | Zero-fill; backs `ND_MEMZERO` (pre-zero for partial initializers) |
| `REALC` | ptr, new_size | `realloc` |
| `CALC` | nmemb, size | `calloc` |
| `MALCA` | size, alignment | `aligned_alloc`; `NULL` if the alignment is not a power of two |

`MALC`, `ALCA`, `ALCAA`, `ALCV` and `ALCB` share one allocation helper (`vm_heap_alloc_ex`) and differ only in the block's kind. All of them return 16-byte aligned storage.

### Allocator

Blocks come from a two-level segregated-fit allocator (`src/core/heap_alloc.c`) with splitting and coalescing, over the whole heap segment. Its bookkeeping (block records, free lists and a granule map) is in host memory, never in the heap, so guest writes through a stale or overrun pointer cannot corrupt it and a freed block's bytes are not touched. A block has one byte more than was requested, so a pointer one past the end is not the start of the next block.

| Topic | Rule |
|---|---|
| Interior pointers | `DYNOBJSZ` and the MSan unpoisoning find a pointer's block through a bit per granule marking block starts, scanning back to the nearest one |
| `free` | A pointer that does not start a live block, or starts an `alloca`/VLA block, is reported as a double free. A block freed and then handed out again at the same address is not detected |
| `realloc` | Keeps the block when the new size fits it, else moves the contents |

### Automatic storage

`HMRK` (VLA declaration), `HREL` (block exit) and a check in `LEV3` (frame exit) free the `alloca` and VLA blocks of the block or frame that ends. Each thread has its own list of live automatic blocks, and each mark is that list's length when it was pushed.

| Topic | Rule |
|---|---|
| Release | `HREL` frees `ALLOC_KIND_FRAME` blocks from the mark up and keeps `ALLOC_KIND_ALLOCA` ones. `LEV3` and `longjmp` free both |
| Threads | `heap_marks` and `frame_allocs` are swapped with `ExecState`. `thrd_exit` releases a worker's leftover marks, and a worker's list is freed with its stack |
| `CALLT` | A tail call reuses the caller's frame and may carry a heap-resident VLA pointer as an argument, so it only drops the caller's `heap_marks` entries and frees nothing |
| `longjmp`, failed `__builtin_assert` | Both free the blocks of every frame deeper than the target |
