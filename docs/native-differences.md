# Native Output Differences

Where a native build, `--emit=expanded` and `--emit=lowered` output differs from the VM, and what they refuse.

## Refused

Constructs with VM-only semantics are a compile error rather than divergent C:

| Construct | Notes |
|---|---|
| Pointer in a union, or at a misaligned offset, of a `_Thread_local` or function-local global with a wide `_BitInt` bit-field | See [wide bit-fields](#wide-_bitint-bit-fields) |
| A static union with bytes from a comptime variable or `GlobalVarSetInitData` that no single member holds | Initialize it through a member, or use a member that covers the whole union |
| `__builtin_pc_function_name`, `__builtin_pc_source_location` | VM source-map builtins |

`_Decimal32/64/128` pass through as GNU decimal syntax: gcc accepts it, and clang gets a guarded `#error` with a clear message.

## Output shape

| Topic | Behaviour |
|---|---|
| Local variables | Hoisted to one declaration list at the top of each function; initializers become assignments. Braces are kept for readability only. |
| Name clash | A local that collides with a global, function or typedef it also uses is renamed `name__cccc_N`; the global is never renamed. Grep for the suffix if a local seems missing. |
| Typedef shadowing a header's | A program's own `typedef struct token_t token_t;` beside a system header's `typedef struct au_token token_t;` is renamed `token_t__cccc_dupN`; the header keeps the name and uses of the struct are spelled `struct token_t`. |
| Anonymous struct/union | Tag `__cccc_anon<N>` in `--emit=expanded`/a native build; every use names the same type |
| C11 anonymous members, header-owned types | Keep their inline spelling |
| `--emit=lowered` | Anonymous aggregates stay inline |
| Evaluation order | Operands whose order could be observed are held in `__cccc_sN` temporaries, so the host compiler's order does not matter |

```c
static struct { int loc; void *fn; } buf[4];   // source
static struct __cccc_anon0 buf[4];             // output
```

## Evaluation order

The output follows the VM: callee then arguments, and binary operands, left to right; `a = b` evaluates `b` first, and `a += b` reads `a` first.

```c
return g + bump();                  // source
return ({ __auto_type __cccc_s0 = g; __cccc_s0 + bump(); });   // output
```

This holds for the operands of `__atomic_*` builtins and the arguments of a block call too. A local that no other operand writes and whose address is never taken stays in place; so does everything without side effects.[^order]

## Undefined behaviour

Where C leaves a result undefined, the VM defines it and native output matches:

| Construct | VM | Native |
|---|---|---|
| Signed overflow | Wraps | `-fwrapv` |
| Access through a pointer of another type | No aliasing rules | `-fno-strict-aliasing` |
| Shift count outside the operand's width, or negative | Shifts 64 bits by `count & 63`, then narrows: `int 1 << 33` is `0` | Same, spelled out where the count is not a constant inside the width |
| Integer `/` or `%` by zero | `DIVISION BY ZERO`, exit 255 | Same message and exit code, through `__CCCC_IDIV` |
| `INT_MIN / -1`, `INT_MIN % -1` | `INT_MIN`, `0` | Same |
| Float to integer out of range | The nearest value of the integer type, `0` for NaN, and `FE_INVALID`: `(int)5e9` is `2147483647`, `(unsigned char)-1.0` is `0` | Same, through `__cccc_f2i64` and its relatives. Not between vectors |

`--emit=lowered` output keeps the plain `/` and `%`; `__int128` and wide `_BitInt` operands keep the host's shift and divide.

## Behaviour differences

The emitted C behaves as the VM does, except:

| Construct | VM | Native |
|---|---|---|
| `asm(...)` | No-op; `-fasm-passthru` calls it via FFI | Emitted verbatim, run by the host |
| File-scope `asm("...")` | No-op (`-Wignored-features`) | Emitted verbatim ([inline-asm.md](inline-asm.md#file-scope-asm)) |
| Extended `asm` / `asm goto` | No-op; outputs keep their value | Emitted verbatim with qualifiers, operands, clobbers, labels |
| `__builtin_return_address(n)` | VM bytecode offset | Real host address |
| `__builtin_dynamic_object_size` | Exact from the allocation header | Host builtin: exact only when the optimizer sees the allocation (`-O2`) |
| `__builtin_unreachable`, `__builtin_trap` | Trap, exit 255 after the `atexit` handlers and destructors | `__builtin_trap()`: the process dies and no handler runs |
| `vector_size` arithmetic, vectors by value | Compile error | Runs ([vectors.md](vectors.md)) |
| Call through a null function pointer | `call through a null function pointer`, exit 255 | `SIGSEGV`/`SIGBUS` |
| Call through an invalid function pointer | `invalid indirect call target`, exit 255 | `SIGSEGV`/`SIGBUS` |
| `__builtin_alloca` with a VLA in a loop | Fresh address per call | Host-defined; clang `-O0` may reuse a slot |
| Backward `goto` to above a VLA, with an earlier VLA in scope | Old copy freed | Host-defined; clang `-O0` keeps every copy and can overflow the stack |
| Unused call to a `pure` or `const` function | Skipped | The host decides: gcc skips it even at `-O0`, clang `-O0` runs it |
| Tail calls | Constant stack | Best effort; pass `-- -O2` |
| `void` entry function falling off the end | Exit 0 | Whatever the ABI left in the return register |
| `%L` on integer conversions | `L` is `ll` | Host libc: glibc agrees, BSD/Apple use 32 bits |
| Zero-sized union through varargs | Consumes no slot | Host ABI passes a register; the read is garbage |
| `constructor(N)` priority | Honoured | Honoured by clang and Linux gcc; on gcc for macOS a dispatcher calls the constructors in priority order[^prio] |
| A struct with an unnamed bit-field, a native build with gcc on macOS | Apple layout, as clang | Fails to compile: gcc lays it out per AAPCS64, so the layout guard rejects the struct |
| `= {0}` on an array, `static`, union or compound literal of `mbstate_t`, `fenv_t`, `max_align_t` | Zeroed | Host compile error |
| `sizeof`/`_Alignof` of a host-header type in a bit-field width or initialized-global image | Folded against CCCC's layout | Stays folded |

## Runtime shims

| Feature | Emitted as |
|---|---|
| `_BitInt(65..128)` | Aligned 16 on every target (like `__int128`); differs from clang/gcc on x86_64, so do not share such objects |
| `_BitInt(N>128)` | A `struct { unsigned long long w[K]; }` plus emitted helper functions (the VM does not run it); size and alignment match the VM. A static initializer must be a constant that fits in 128 bits |
| C23 `<math.h>` functions host libms lack (`exp10`, `sinpi` family, `exp2m1`/`log2p1`/`pown`/`rootn` family, `fmaximum` family, `totalorder`, `canonicalize`, payload and `fromfp` families, `roundeven`, `nextup`, `nextdown`, the narrowing `fadd` and `dadd` families) | `static __cccc_native_<name>`, the same code the VM runs; `l` variants compute in `double` |
| `memset_explicit`, `memalignment`, `free_sized`, `free_aligned_sized` | Static functions from the same shared runtime |

## Variable-length array parameters

A parameter whose pointee length reads an earlier parameter (`int (*a)[n]`, `int a[][n]`) is spelled by position:

| Where | Spelling |
|---|---|
| Prototype, function-pointer type | `int (*a)[*]` |
| Definition | `int (*a)[n]`, with the real parameter names |
| Call-site cast, compiler temporary | `void *` |

A length with side effects (`int (*a)[g()]`) is evaluated once per call, as in the VM. The parameter is taken as `void *__cccc_p_a` and declared as `int (*a)[tmp] = __cccc_p_a;` after the lengths are computed, so the prototype of such a function also says `void *`.

`[*]` is accepted in source in a prototype that is not a definition:

```c
int f(int n, int a[n][*]);   // ok
int f(int n, int a[n][*]) {  // error: star modifier used outside of function prototype
```

## Wide `_BitInt` bit-fields

A bit-field of a `_BitInt` wider than 128 bits has no C spelling, so the struct becomes a byte array in CCCC's layout and members are read and written at CCCC offsets:

```c
struct S { int tag; _BitInt(256) f : 193; };
struct S s;
s.f = 3;   // __cccc_bitfield_insert(...) on the bytes of s
s.tag = 7; // (*(int *)((unsigned char *)&s + 0)) = 7
```

`sizeof`, `_Alignof` and offsets match the VM, including under `packed`. Address-of members, copies, by-value arguments and returns, nested and anonymous members, flexible array members and global initializers all work.

A global initializer holding a pointer inside a union, or at a misaligned (`packed`) offset, is stored by a startup constructor, and the global is emitted without its top-level `const`.[^ctor] A `_Thread_local` or function-local global holding such a pointer is refused.

[^order]: An array member read from a returned struct (`f().a`) is held by holding the struct, unless the expression's value is a pointer (`*off(f().a, g())`), which the host orders.

[^ctor]: The constructor has priority 101 (none on gcc for macOS), so a user constructor of priority 101 or lower that runs first sees a null pointer.

[^prio]: gcc on Mach-O has no constructor priorities. When a program uses one, the output spells every constructor and destructor through `__CCCC_CTOR`/`__CCCC_DTOR` macros that expand to nothing there, and one constructor and one destructor call them in priority order. The order holds within the generated file only.
