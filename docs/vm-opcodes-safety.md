# Safety Opcodes

The opcodes behind the [safety detectors](safety.md). Codegen emits them only when their flag is on, so `-0` bytecode has none. None has a native build equivalent.

## Dispatch

Every safety opcode is declared `XS(...)` in `OPS_X` and shares one label, `op_safety`, in the dispatch loop. The handlers live in `src/core/safety_*.c` and run through `cc_safety_exec`. A fault returns nonzero, sets `vm->runtime_fault_op` to the opcode's name and takes the same trap path as other VM errors, so [debug-on-crash](debugger-crash.md#auto-debug-on-crash) stops with that name.

## Pointer checks

| Opcode | Description | Flag |
|---|---|---|
| `CHKP3` | Pointer validity: NULL, use after free, heap range, dangling stack | `uaf`, `dangling`, `bounds` |
| `CHKB`, `CHKBN` | `p + n` and `p - n` against the allocation `p` points into | `bounds` |
| `CHKD` | A dereference of `access_size` bytes against the allocation | `bounds` |
| `CHKBS` | A scaled offset against a compile-time array size | `bounds` |
| `CHKA3` | Alignment of an address | `alignment` |
| `MARKP`, `CHKPA` | Record the object a pointer points at; check arithmetic against it | `arith` |
| `CHKT3` | Effective type: check, stamp, clear, copy, set or share a range | `types` |

`CHKT3` carries a mode: check on a load, stamp on a store, clear for a union member store, copy or clear after `MCPY` and `MSET`, and share when the address of a union member is taken: shared bytes are not checked again until their memory is freed. The shadow is one byte per heap and global byte, allocated on first use.

## Race checks

| Opcode | Description | Flag |
|---|---|---|
| `RACECHK` | Check a byte range of the object at `regs[rs]`, and skip the next accesses it stands for | `thread-safety` |
| `RACEATOM` | Check an atomic access that has no atomic opcode (`float`, `double`, struct), and skip the plain ones that carry it out | `thread-safety` |
| `RACEFENCE` | `atomic_thread_fence`, with its order | `thread-safety` |

`-fthread-safety` checks ordinary and atomic loads and stores in their own handlers (`src/core/race.c`), once the program has started a second thread. Each thread has a vector clock, and each 8 bytes of memory keep the last four accesses. `RACECHK` narrows a bit-field access, which loads and stores the whole container, to the bytes its run of bit-fields covers. For a bit-field of a packed struct, accessed in pieces, it widens the check to that run; its offset is signed.

## Frame opcodes

A function compiled under `stack-canaries`, `dangling`, `arith` or `uninit` has `FRMENT` right after `ENT3` and `FRMEXIT` before `LEV3` or `CALLT`.

| Opcode | Description |
|---|---|
| `FRMENT` | Writes the canary at `bp[-1]` (shifting spilled parameters down one slot), records the saved frame pointer and return address, pushes the frame epoch, and clears the new frame's uninit marks |
| `FRMEXIT` | Retires the frame's epoch and its blocks', checks the canary, and compares the saved registers with the record |
| `STKTAG` | Tags an escaping local's address range with the epoch of the scope that owns it, or marks pushed variadic arguments as in use |
| `SCOPEIN`, `SCOPEOUT` | Open and close a block's own epoch under `dangling`, for a block that declares a local whose address escapes; also emitted before a `goto` that leaves epoch blocks; a computed `goto *p` emits one for what every label leaves, then one per label that leaves more, behind a compare with `p` |
| `CHKI`, `MARKI` | Read check and write mark for `uninit` |

The first `FRMENT` operand holds flag bits (canary, epoch) and the spilled parameter count above bit 8. The second indexes the frame's address ranges to mark as in use, 0 for none. `FRMEXIT` holds canary and epoch bits. `STKTAG` carries the depth of the owning block above bit 13 (0 is the frame); `SCOPEIN` and `SCOPEOUT` take that depth, and `SCOPEIN` first retires any epoch at that depth or deeper left by a jump out of an earlier visit.

## Per-thread state

Epochs, intervals and the recorded saved registers live in `ExecState` and are swapped with the thread. `longjmp` and the debugger's return and restart drop the entries of the frames they discard through `cc_safety_frames_unwind`.

## Arithmetic

`ADDC`, `SUBC`, `MULC` and `DIVC` are the overflow-checked forms of the integer operations.
