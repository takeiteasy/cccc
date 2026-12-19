# VM Heap

`malloc` and friends allocate from the VM heap by default.

## Allocation

`malloc`, `calloc`, `realloc`, `aligned_alloc` and `free` (also C23 `free_sized` and `free_aligned_sized`) run on the VM heap. A double `free`, or a `free` of a pointer that does not start an allocation, is reported, and `__builtin_dynamic_object_size` can answer for a heap pointer.

Freed blocks are reused: adjacent free blocks merge, and a block is split to fit a smaller request. Every allocation, including `alloca`, VLAs and `__block` boxes, is aligned to 16 bytes, enough for every built-in scalar type. A block keeps its bytes between `free` and reuse, so reading freed memory is not an error, and memory from `malloc` is not zeroed (use `calloc`).

The heap is the 64 MB the VM reserves. A `malloc` returns `NULL` when no free run of that size is left.

| Option | Effect |
|---|---|
| `-fno-vm-heap`, `-fno-vm-heap` | Route `malloc`/`free` through the host allocator instead. Affects the compiled program only; `[[cccc::comptime]]` code always allocates from the VM heap |

The allocator keeps its records outside the heap, so a program that writes through a freed or overrun pointer corrupts only its own data.

## `alloca` and VLAs

`alloca` and VLA storage would grow the heap without bound in a long loop or deep recursion, so it is freed:

| Storage | Freed |
|---|---|
| A VLA | At the exit of the block that declared it, and as a backstop at the frame's exit |
| `__builtin_alloca` | At the frame's exit (its lifetime is the whole function) |
| `malloc`, `__block` boxes | By `free`; a `__block` box is never freed on its own, since a `Block_copy`'d block may outlive its frame |

Each thread frees its own storage. A thread ending through `thrd_exit` has its outstanding storage freed.

## Object sizes

`__builtin_dynamic_object_size(p, type)` answers for a heap pointer (base or interior), for `alloca`/VLA storage and for statically known objects. A stack object seen through an opaque pointer, a freed pointer and an out-of-range pointer give the conservative answer: `(size_t)-1` for types 0 and 1, `0` for types 2 and 3.

## Memory opcodes

The opcodes and the allocator behind this are in [vm-opcodes-memory.md](vm-opcodes-memory.md).
