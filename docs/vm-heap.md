# VM Heap

`malloc` and friends allocate from the VM heap by default.

## Allocation

`malloc`, `calloc`, `realloc`, `aligned_alloc` and `free` (also C23 `free_sized` and `free_aligned_sized`) run on the VM heap. Each allocation carries a header recording its size and whether it was freed, so a double `free` is reported and `__builtin_dynamic_object_size` can answer for a heap pointer.

Every allocation, including `alloca`, VLAs and `__block` boxes, is aligned to 16 bytes, enough for every built-in scalar type. The heap is a bump allocator. `free` marks an allocation freed and never moves the bump pointer back, so ordinary allocations are not returned until the process exits.

| Option | Effect |
|---|---|
| `-V`, `--no-vm-heap` | Route `malloc`/`free` through the host allocator instead. Affects the compiled program only; `[[cccc::comptime]]` code always allocates from the VM heap |

## `alloca` and VLAs

`alloca` and VLA storage would grow the heap without bound in a long loop or deep recursion, so it is reclaimed:

| Storage | Reclaimed |
|---|---|
| A VLA | At the exit of the block that declared it, and as a backstop at the frame's exit |
| `__builtin_alloca` | At the frame's exit (its lifetime is the whole function) |
| `malloc`, `__block` boxes | Never; a `Block_copy`'d block may outlive its frame |

Reclamation is off when the program uses `__builtin_dynamic_object_size` (it resolves interior pointers through the allocation table, which a reused address would make ambiguous) and once a thread has been created. Each thread reclaims only its own storage: another thread's allocation above a block's starting point stops the rewind there, so that storage is reclaimed partially. A thread ending through `thrd_exit` has its outstanding storage reclaimed.

## Object sizes

`__builtin_dynamic_object_size(p, type)` answers for a heap pointer (base or interior), for `alloca`/VLA storage and for statically known objects. A stack object seen through an opaque pointer, a freed pointer and an out-of-range pointer give the conservative answer: `(size_t)-1` for types 0 and 1, `0` for types 2 and 3.

## Memory opcodes

The opcodes behind this are in [vm-opcodes-misc.md](vm-opcodes-memory.md).
