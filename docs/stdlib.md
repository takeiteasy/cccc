# Standard Library and Built-in Functions

CCCC's C23 standard library and `__builtin_*`
surface — what's implemented, what's a thin host hand-off, and known
FFI/ABI edge cases. See [coverage.md](coverage.md) for language-level
conformance and [native.md](native.md) for how this surface behaves
under a native build.

---

CCCC provides a built-in standard library (embedded via `src/core/std_table.c`) and
a subset of GCC's `__builtin_*` functions. The standard library headers
in `include/` are compiled into the binary; the builtins are lowered directly
in the compiler and do not require any header include or host libc linkage.

A guest program can define its own function under a name that also happens
to be a registered FFI symbol (e.g. `long labs(long x) { ... }`) — a real
function *definition* always shadows the registered host symbol, and calls
to that name compile to an ordinary in-VM `CALL` to the guest's own body.
A bare *declaration* with no body — the ordinary case for calling libc —
still resolves to the host function through FFI as usual; only a body wins.

### Built-in Functions

CCCC supports a subset of GCC's `__builtin_*` functions. These are parsed and
lowered directly in the compiler — they do not require any header include and
do not link against host libc.

#### Math Constants

| Builtin | Return type | Description |
|---------|-------------|-------------|
| `__builtin_huge_val()` | `double` | Positive infinity (double) |
| `__builtin_huge_valf()` | `float` | Positive infinity (float) |
| `__builtin_huge_vall()` | `long double` | Positive infinity (long double) |
| `__builtin_inf()` | `double` | Positive infinity |
| `__builtin_inff()` | `float` | Positive infinity (float) |
| `__builtin_infl()` | `long double` | Positive infinity (long double) |
| `__builtin_nan(tag)` | `double` | NaN; `tag` is a string literal (ignored) |
| `__builtin_nanf(tag)` | `float` | NaN (float) |
| `__builtin_nanl(tag)` | `long double` | NaN (long double) |

#### Math Predicates

`x` has a floating type and is evaluated once; a constant `x` folds, except in
the last two rows. `__builtin_iseqsig` needs only one floating argument. The
`<math.h>` classification macros use these builtins, and also take integers.

| Builtin | Description |
|---------|-------------|
| `__builtin_isnan(x)` | Non-zero if `x` is NaN |
| `__builtin_isinf(x)` | Non-zero if `x` is infinite |
| `__builtin_isfinite(x)` | Non-zero if `x` is finite (not NaN, not infinite) |
| `__builtin_isnormal(x)` | Non-zero if `x` is normal (not zero, subnormal, infinite or NaN) |
| `__builtin_signbit(x)` | Non-zero if the sign bit of `x` is set |
| `__builtin_fpclassify(nan, inf, normal, subnormal, zero, x)` | The argument matching the class of `x` |
| `__builtin_issignaling(x)` | Non-zero if `x` is a signaling NaN |
| `__builtin_iseqsig(x, y)` | `x == y`, raising `FE_INVALID` if either is NaN |

#### Type-Generic Calls

`__builtin_tgmath(f..., x...)` takes two or more functions, then one set of
arguments. The parameters that differ between the functions pick the one called:
the widest real type among those arguments, complex if any is complex, with an
integer counting as `double`.

```c
__builtin_tgmath(sqrtf, sqrt, sqrtl, x)   // what <tgmath.h>'s sqrt(x) expands to
```

#### Compiler Introspection

| Builtin | Description |
|---------|-------------|
| `__builtin_constant_p(expr)` | `1` if `expr` is a compile-time constant, else `0`; a string literal counts as constant |
| `__builtin_types_compatible_p(t1, t2)` | `1` if types `t1` and `t2` are compatible. Top-level `const`/`volatile`/`restrict` are ignored (`int` / `const int` → `1`); qualifiers below the top level are honored (`char *` / `const char *` → `0`), as is `_Atomic` (`_Atomic int *` / `int *` → `0`). [^n1] |
| `__builtin_classify_type(expr)` | Small integer classifying `expr`'s type (gcc's `typeclass.h` codes where a matching CCCC type exists — `1`=integer, `2`=char, `3`=enum, `4`=bool, `5`=pointer, `8`=real, `9`=complex, `10`=function, `12`=struct, `13`=union, `14`=array). [^n2] |
| `__builtin_choose_expr(c, e1, e2)` | Compile-time select: `e1` if constant `c` is non-zero, else `e2`. Result carries the chosen arm's type; the unchosen arm is parsed but not evaluated |
| `__builtin_expect(expr, hint)` | Returns `expr`; `hint` is a branch-prediction hint (ignored) |
| `__builtin_prefetch(addr, [rw], [locality])` | Cache prefetch hint; `addr` is evaluated for side effects, hint args are ignored |
| `__builtin_assume(expr)` | Optimizer hint; `expr` is **not** evaluated (matches Clang/GCC semantics) |
| `__builtin_offsetof(type, member)` | Offset of `member` within `type`; `member` may be a chain such as `a.b[i]`. A constant unless a subscript is not. A bit-field or incomplete type is an error. `offsetof` expands to it |

#### Memory and Control Flow

| Builtin | Description |
|---------|-------------|
| `__builtin_alloca(size)` | Dynamically allocate `size` bytes on the stack. There is no `alloca` declaration or `<alloca.h>` |
| `__builtin_alloca_with_align(size, align)` | Like `__builtin_alloca`, aligned to `align` bits: a constant power of two from 8 to 2147483648. The VM never aligns to less than 16 bytes |
| `__builtin_frame_address(0)` | Returns the current frame's base pointer (level 0 only) |
| `__builtin_return_address(n)` | Returns the return address `n` frames up the call stack (all levels supported). [^n3] |
| `__builtin_pc_function_name(pc)` | Maps a VM bytecode offset (`void*` as returned by `__builtin_return_address`) to the name (`const char*`) of the enclosing C function. [^n4] |
| `__builtin_pc_source_location(pc, &file, &line)` | Maps a VM bytecode offset to a source file name and 1-based line number. [^n5] |
| `__builtin_object_size(ptr, type)` | Compile-time object-size computation for statically-known objects (local/global arrays, scalars, struct members reachable via constant-offset chains). [^n6] |
| `__builtin_dynamic_object_size(ptr, type)` | Runtime object-size query. For statically-known objects (stack/global arrays, constant-offset chains — including constant pointer subtraction, e.g. `buf + 16 - 4` — ternary expressions where both branches are statically resolvable) the result is folded to a compile-time constant (identical to `__builtin_object_size`). **Heap** (`malloc`/`calloc`/`realloc`, which lower to the `MALC` VM-heap opcode, and `alloca`/VLA buffers, which lower to the sibling `ALCA`, `ALCAA` and `ALCV` opcodes — blocks of the VM heap like `MALC`'s): the `DYNOBJSZ` opcode finds the containing block in the heap allocator and returns its requested size minus the offset — this works for both base pointers and **interior pointers** (`p + k`), resolving to the exact remaining byte count. [^n7] |
| `__builtin_unreachable()` | Marks an unreachable code path; halts the VM if executed |

#### String Builtins

These are forwarded to libc via a private stub bound to the real libc name, not FFI-registered under their own name, and require the matching libc function to be available. They do not require `#include <string.h>` on the VM path, and not under a native build/`--emit=expanded`/`--emit=lowered` either: the serializer prints each of these six by its literal `__builtin_` spelling (the same way `__builtin_alloca` already prints unconditionally), which every supported host compiler recognises as a builtin needing no declaration — matching real GCC/clang, which reject an explicit prototype for one of these names outright ("conflicting types ... is a builtin"). A user-supplied `#include <string.h>` is still compatible; it declares the plain libc name, which the generated call never references.

| Builtin | Return type | Description |
|---------|-------------|-------------|
| `__builtin_strlen(s)` | `long` | Equivalent to `strlen(s)` |
| `__builtin_strcmp(a, b)` | `int` | Equivalent to `strcmp(a, b)` |
| `__builtin_memset(s, c, n)` | `void *` | Equivalent to `memset(s, c, n)` |
| `__builtin_memcpy(d, s, n)` | `void *` | Equivalent to `memcpy(d, s, n)` |
| `__builtin_memmove(d, s, n)` | `void *` | Equivalent to `memmove(d, s, n)` |
| `__builtin_memcmp(a, b, n)` | `int` | Equivalent to `memcmp(a, b, n)` |
| `__builtin_malloc(n)` | `void *` | Equivalent to `malloc(n)` |
| `__builtin_free(p)` | `void` | Equivalent to `free(p)` |

#### Math Builtins

Each name below, and its `f` (float) and `l` (long double) form, forwards to the libm function of the same name. No `#include <math.h>` is needed, and a program's own `fabs` does not conflict. Arguments convert to the parameter type, so `__builtin_fabs(-42)` takes an `int`. Under a native build/`--emit=expanded`/`--emit=lowered` the serializer prints the literal `__builtin_` spelling. Calls with constant arguments fold at compile time, so they work in static initializers, `constexpr` and `_Static_assert`. Every row except the rounding, `copysign`, `fmin`, `fmax` and `fabs` functions folds only when every argument and the result are finite, `ilogb` never folds, and a signaling-NaN argument never folds; those calls stay run-time calls so `errno` and FP exceptions still happen.[^libm-fold]

| Builtin | Arguments | Description |
|---------|-----------|-------------|
| `__builtin_fabs` | `x` | Absolute value |
| `__builtin_sqrt` | `x` | Square root |
| `__builtin_floor`, `__builtin_ceil`, `__builtin_trunc`, `__builtin_round` | `x` | Rounding |
| `__builtin_copysign` | `x, y` | `x` with the sign of `y` |
| `__builtin_fmin`, `__builtin_fmax` | `x, y` | Smaller / larger value |
| `__builtin_fma` | `x, y, z` | `x * y + z` with a single rounding |
| `__builtin_sin`, `__builtin_cos`, `__builtin_tan` | `x` | Trigonometric functions |
| `__builtin_asin`, `__builtin_acos`, `__builtin_atan` | `x` | Inverse trigonometric functions |
| `__builtin_atan2`, `__builtin_fmod`, `__builtin_pow` | `x, y` | Same argument order as the libm functions |
| `__builtin_rint` | `x` | Round using the current rounding mode |
| `__builtin_ldexp` | `x, e` | `x * 2^e`; `e` is an `int` |
| `__builtin_ilogb` | `x` | Binary exponent of `x`, as an `int` |

#### Variadic Argument Macros (`__builtin_va_*`)

When `<stdarg.h>` is included, the following macros are available as aliases for the standard `va_*` macros:

| Macro | Equivalent |
|-------|------------|
| `__builtin_va_start(ap, last)` | `va_start(ap, last)` (`va_start(ap)` also in C23) |
| `__builtin_va_end(ap)` | `va_end(ap)` |
| `__builtin_va_copy(d, s)` | `va_copy(d, s)` |
| `__builtin_va_arg(ap, type)` | `va_arg(ap, type)` |

These require `ap` to be of type `va_list` (the struct defined in `<stdarg.h>`). `__builtin_va_list` and `__gnuc_va_list` name the same struct, so `va_list` is one type even under real system headers.

#### Atomic Operations

| Builtin | Description |
|---------|-------------|
| `__builtin_compare_and_swap(addr, old, new)` | CAS; returns bool |
| `__builtin_atomic_thread_fence(order)` | Cross-thread memory fence; no VM opcode, lowers to `__atomic_thread_fence(order)` under a native build |
| `__builtin_atomic_signal_fence(order)` | Compiler-only (signal-handler) fence; no VM opcode, lowers to `__atomic_signal_fence(order)` under a native build |

GCC's `__atomic_*` builtins work on 1/2/4/8-byte integer and pointer objects; `__atomic_load_n` and `__atomic_store_n` also take floating types, structs and unions. The VM runs every operation sequentially consistent. A native build and `--emit=expanded` emit the constant memory-order and `weak` arguments of `__atomic_*` (an order the builtin rejects, such as a release load, becomes `seq_cst`, as does a computed one), and emit a fetch-and-op as the single host builtin (`ldadd` on arm64) for 1/2/4/8-byte integers and for pointer add/sub; a `_Bool`, float or wider operand keeps a compare-exchange loop. `_Atomic` compound assignment and `++`/`--` (`+ - & | ^` with an integer operand, including a struct member) take the same builtin; `* / % << >>`, a float operand and an `_Atomic` ntarray element keep the loop. A pointer moves by bytes in `__atomic_*` and by its pointee size in `<stdatomic.h>`.

| Builtin | Description |
|---------|-------------|
| `__atomic_load_n` / `__atomic_store_n` / `__atomic_exchange_n` / `__atomic_compare_exchange_n` | Value forms |
| `__atomic_fetch_{add,sub,and,or,xor}` | Return the old value |
| `__atomic_thread_fence` / `__atomic_signal_fence` | Fences |

All of them are reported by `__has_builtin`.

#### Bit-Manipulation Builtins

These are implemented as VM opcodes. The `ll` variants operate on 64-bit
values; the non-`ll` variants operate on 32-bit (unsigned int) values.

Behaviour for zero input on `clz`/`ctz` is undefined (as in GCC). `ffs(0)`
returns `0` by definition.

| Builtin | Return type | Description |
|---------|-------------|-------------|
| `__builtin_clz(x)` | `int` | Count leading zeros (32-bit) |
| `__builtin_clzll(x)` | `int` | Count leading zeros (64-bit) |
| `__builtin_ctz(x)` | `int` | Count trailing zeros (32-bit) |
| `__builtin_ctzll(x)` | `int` | Count trailing zeros (64-bit) |
| `__builtin_popcount(x)` | `int` | Population count (number of set bits, 32-bit) |
| `__builtin_popcountll(x)` | `int` | Population count (64-bit) |
| `__builtin_parity(x)` | `int` | Parity: `1` if odd number of set bits, else `0` (32-bit) |
| `__builtin_parityll(x)` | `int` | Parity (64-bit) |
| `__builtin_ffs(x)` | `int` | Index (1-based) of lowest set bit; `0` if `x == 0` (32-bit) |
| `__builtin_ffsll(x)` | `int` | `ffs` for 64-bit values |
| `__builtin_bswap16(x)` | `unsigned short` | Byte-swap a 16-bit value |
| `__builtin_bswap32(x)` | `unsigned int` | Byte-swap a 32-bit value |
| `__builtin_bswap64(x)` | `unsigned long` | Byte-swap a 64-bit value |

Width-variant pairs (`clz`/`clzll`, `ctz`/`ctzll`, etc.) share a single VM
opcode (`CLZ`, `CTZ`, `FFS`) with a width operand. The byte-swap variants share
the `BSWAP` opcode.

#### Checked Arithmetic Builtins

These perform the arithmetic and report whether the result overflowed.

```c
int __builtin_add_overflow(a, b, result_ptr)
int __builtin_sub_overflow(a, b, result_ptr)
int __builtin_mul_overflow(a, b, result_ptr)
```

- Computes `a OP b`.
- Stores the (possibly wrapped) result through `result_ptr`.
- Returns non-zero (true) if the result overflowed for the type of `*result_ptr`.
- The result type is determined by the type of `*result_ptr`.
- All standard integer widths (char through long long) and their unsigned
  variants are supported.
- Implemented via the `IOVFL` VM opcode.

**Example:**

```c
#include <limits.h>

int sz;
if (__builtin_mul_overflow(base->size, len, &sz))
    error("array size overflow");

long long r;
if (__builtin_mul_overflow(a, b, &r))
    handle_overflow();
```

---

### Standard Library Headers

CCCC provides the C23 library headers, `<dlfcn.h>` and a set of POSIX headers over the host's libc ([posix.md](posix.md)). POSIX headers it does not bundle (`<pthread.h>`, `<sys/socket.h>`, ...) are not provided; a call to one of their functions is an undeclared-function error. Under [`-ffreestanding`](cli.md#-f-flags) none of these functions exist for the program.

#### C89 / C90

| Header | Status | Notes |
|---|---|---|
| `<assert.h>` | ✓ | |
| `<ctype.h>` | ✓ | Character classification and conversion. |
| `<errno.h>` | ✓ | `errno` aliases the host's real per-thread errno via an accessor function (`#define errno (*__cccc_errno_ptr())`, same pattern as `stdin`/`stdout`/`stderr` in `<stdio.h>`), so a failing host-backed call (`fopen`, `strtol`, etc.) is actually observable from guest code. `EDOM` and `ERANGE` are fixed; `EILSEQ` and the POSIX `E*` codes take the host's values. [^n9] |
| `<float.h>` | ✓ | Correct single-precision (`FLT_*`) values distinct from `DBL_*`/`LDBL_*`, and `FLT16_*` for `_Float16` from C23. [^n10] |
| `<limits.h>` | ✓ | Full `CHAR_BIT`/`SCHAR_*`/`UCHAR_MAX`/`SHRT_*`/`INT_*`/`LONG_*`/`LLONG_*`/`BITINT_MAXWIDTH` set, plus `CHAR_MIN`/`CHAR_MAX` defined in terms of `SCHAR_MIN`/`SCHAR_MAX` -- plain `char` is signed on every CCCC platform (`ty_char`, `src/core/type.c`), and a native build unconditionally forwards `-fsigned-char` to the host `cc`, so this holds on both the VM and native paths. [^n11] |
| `<locale.h>` | ✓ | Host locale APIs registered (`setlocale`, `localeconv`, `struct lconv` with the C99 `int_*` members in the host's order). `LC_*` category constants use CCCC's own canonical numbering (`ALL`=0/`COLLATE`=1/`CTYPE`=2/`MONETARY`=3/`NUMERIC`=4/`TIME`=5), translated to the host's real values by `wrap_setlocale` (`src/stdlib/locale.c`) before calling the host `setlocale()`. [^n12] |
| `<math.h>` | ✓ | Full C99 function set registered; C23 IEC 60559:2020 interchange/classification functions (`fmaximum`/`fminimum` family, `totalorder`/`totalordermag`, `canonicalize`, `getpayload`/`setpayload`/`setpayloadsig`, `llogb`, `fromfp`/`ufromfp`/`fromfpx`/`ufromfpx`, `issignaling`/`iseqsig`/`iscanonical`), `roundeven`, `nextup`/`nextdown`, `exp2m1`/`exp10m1`/`log2p1`/`log10p1`/`logp1`/`rsqrt`/`powr`/`pown`/`rootn`/`compoundn` and the narrowing `fadd`/`dadd`/`fsub`/`dsub`/`fmul`/`dmul`/`fdiv`/`ddiv`/`ffma`/`dfma`/`fsqrt`/`dsqrt` families (`fadd`, `faddl`, `daddl`, ...; rounded once, from the exact result) implemented in cccc, not FFI -- several are absent from Darwin's libm entirely and glibc only gained `fmaximum`/`fminimum` in 2.35; `isnan`/`isinf`/`signbit`/`fpclassify`/`isnormal`/`isfinite`/`issignaling`/`iseqsig` are type-generic builtins. |
| `<setjmp.h>` | ✓ | CCCC-specific implementation for VM calling convention. [^n16] |
| `<signal.h>` | ✓ | `signal()`, `raise()`, `sig_atomic_t`, `SIG_DFL`/`SIG_IGN`/`SIG_ERR` and the six C signal numbers (`SIGABRT`, `SIGFPE`, `SIGILL`, `SIGINT`, `SIGSEGV`, `SIGTERM`), plus `SIGTRAP` for the debugger. POSIX signals (`SIGUSR1`, `SIGHUP`, ...) are not defined. [^n17] |
| `<stdarg.h>` | ✓ | CCCC-specific implementation for the VM calling convention: `va_list` is a struct tracking position in the register-spill and stack-overflow regions, and `va_start`/`va_arg` expand to VM-ABI pointer arithmetic over `__builtin_frame_address(0)`; `va_start(ap)` without `last` is accepted in C23. [^n19] |
| `<stddef.h>` | ✓ | `max_align_t`: size/alignment 8/8 on macOS, 32/16 on Linux |
| `<stdio.h>` | ✓ | Standard C I/O. `stdin`/`stdout`/`stderr` alias the host's streams through accessor functions. `fpos_t`, `BUFSIZ`, `FILENAME_MAX`, `FOPEN_MAX`, `L_tmpnam` and `TMP_MAX` take the host's sizes and values. |
| `<stdlib.h>` | ✓ | `MB_CUR_MAX` (C17 7.22.1) is genuinely runtime/locale-dependent, unlike `<limits.h>`'s compile-time `MB_LEN_MAX` above, so it's implemented as an accessor shim (`__cccc_mb_cur_max`, same `__cccc_stdout`/`__cccc_errno_ptr` pattern) rather than a macro constant. [^n21] |
| `<string.h>` | ✓ | `strchr`, `strrchr`, `strstr`, `strpbrk` are const-correct via `_Generic` dispatch macros: return type matches const-ness of the input pointer. [^n22] |
| `<time.h>` | ✓ | Time/date (`time`, `mktime`, `timegm`, `localtime`/`localtime_r`, `gmtime`/`gmtime_r`, `asctime`, `ctime`, `strftime`, `difftime`, `clock`, `timespec_get`), `struct tm` (the nine C members; room for the host's two extras follows as `__tm_gmtoff` and `__tm_zone`), `struct timespec`. The POSIX clocks (`clock_gettime`, `nanosleep`) are declared too ([posix.md](posix.md)). |

#### C99

| Header | Status | Notes |
|---|---|---|
| `<complex.h>` | ✓ | Construction/projection macros, arithmetic, and the C99 functions `cabs`, `carg`, `cimag`, `conj`, `cproj`, `creal`, `cpow`, `csqrt`, `cexp`, `clog` and the trigonometric and hyperbolic families with their inverses, each in `f`/`l` form. A complex argument or result passes by address, so complex values work through calls, function pointers, Apple Blocks and `va_arg`. [^n24] |
| `<inttypes.h>` | ✓ | Every `PRI*`/`SCN*` macro for the fixed, least, fast, max and pointer types (`PRIb*`/`SCNb*` included), `imaxdiv_t`, `imaxabs`, `imaxdiv`, `strtoimax`, `strtoumax`, `wcstoimax` and `wcstoumax`. The length modifiers follow the host's `int64_t`, `int_fast16_t` and `int_fast32_t` spellings. |
| `<stdbool.h>` | ✓ | |
| `<stdint.h>` | ✓ | Fixed-width, least and fast types (the fast types follow the host: 16 and 32 bits wide on macOS, 64 on Linux) plus their `_MIN`/`_MAX`/`_WIDTH`/`_C` macros, including `SIZE_MAX`, `PTRDIFF_MIN`/`PTRDIFF_MAX`, `SIG_ATOMIC_MIN`/`SIG_ATOMIC_MAX`, and `WCHAR_MIN`/`WCHAR_MAX`/`WINT_MIN`/`WINT_MAX` (the `WCHAR_*` pair follows `wchar_t`'s own per-platform signedness split, `#include <stddef.h>` -- unsigned on Linux aarch64, signed elsewhere) |
| `<fenv.h>` | ✓ | `FE_*` constants and `fexcept_t`/`fenv_t` sizes are injected from the real host `<fenv.h>` this binary was compiled against (not hardcoded), so rounding-mode and exception-flag calls are correct on whatever platform is running; `FLT_ROUNDS` (`<float.h>`) tracks the dynamic mode via `fegetround()`, on both the VM and a native build paths (the native `__cccc_flt_rounds` shim mirrors the VM's own mapping — it used to call the clang-only `__builtin_flt_rounds()`, which fails to link on real GCC). [^n25] |
| `<tgmath.h>` | ~ | cccc's own copy, whatever `-I` says (glibc's needs GCC 8 and `_Float128`, [#199](https://github.com/takeiteasy/cccc/issues/199)). The C99/C11 type-generic macros, taking real and complex arguments (`sqrt(z)` is `csqrt`, `fabs(z)` is `cabs`), and the C23 ones (`roundeven`, `nextup`, `fmaximum` family, `fromfp` family, `exp10`, `exp2m1`, `log2p1`, `rsqrt`, `powr`, `pown`, `rootn`, `compoundn`, the `*pi` functions, the narrowing `fadd`/`dadd` families); an integer argument counts as `double`; the exponent of `pown`, `rootn` and `compoundn` is a `long long` and does not pick the result type |
| `<wchar.h>` / `<wctype.h>` | ~ | Common wide-character APIs registered, including `wmemcpy`/`wmemmove`/`wmemset`, `fgetws` and the wide printf family (`swprintf`, `wprintf`, `fwprintf`, `vswprintf`, `vwprintf`, `vfwprintf`). The wide printf family runs on the host's engine, so `%b` and decimal floating-point conversions are not available in it. |
| `<iso646.h>` | ✓ | |
| `snprintf`, `vsnprintf` | ✓ | |
| `strtof`, `strtold`, `strtoll`, `strtoull` | ✓ | |
| `llabs`, `lldiv` | ✓ | `div`/`ldiv`/`lldiv` (`<stdlib.h>`) return `div_t`/`ldiv_t`/`lldiv_t` by value; CCCC's own calling convention always returns a struct/union as a pointer in `REG_A0` (the `RETBUF` convention), never the host C ABI's in-register struct return, so `wrap_div`/`wrap_ldiv`/`wrap_lldiv` (`src/stdlib/stdlib.c`) copy the host result into a small thread-local rotating pool (mirroring the VM's own `RETBUF` rotation) and return a pointer to the current slot — a single static result buffer would let a chained call like `f(div(a,b), div(c,d))` clobber the first result before it's read |

#### C11

| Header | Status | Notes |
|---|---|---|
| `<stdalign.h>` | ✓ | |
| `<stdatomic.h>` | ~ | Header present; the fetch, load, store, exchange and compare-exchange operations (and their `_explicit` forms) are genuinely atomic cross-thread on both the VM and a native build, no GIL/mutex needed. Loads and stores take any type, structs and unions included; exchange and compare-exchange take 1/2/4/8-byte integers and pointers. The VM runs every operation at `__ATOMIC_SEQ_CST`; a native build emits a constant `order` and the `weak` flag of an `_explicit` call. [^n26] |
| `<stdnoreturn.h>` | ✓ | |
| `<threads.h>` | ✓ | Thread lifecycle (`thrd_create/join/exit/detach/yield/sleep/current/equal`), mutex (`mtx_init/lock/trylock/timedlock/unlock/destroy`), condition variables (`cnd_init/wait/signal/broadcast/timedwait/destroy`), thread-specific storage (`tss_create/get/set/delete`), and `call_once`; backed by host pthreads. Status codes: `thrd_success` 0, `thrd_busy` 1, `thrd_error` 2, `thrd_nomem` 3, `thrd_timedout` 4. [^n27] |
| `<uchar.h>` | ✓ | `char8_t`, `char16_t`, `char32_t` defined; `mbrtoc16`/`c16rtomb`/`mbrtoc32`/`c32rtomb`/`mbrtoc8`/`c8rtomb` registered (native on glibc where available, shimmed via `mbrtowc`/`wcrtomb` elsewhere). [^n28] |
| `aligned_alloc` | ✓ | Routed through the VM heap (`MALCA` opcode) when the VM heap is enabled (the default); backed by host aligned allocation only under `-fno-vm-heap` |
| `malloc`/`free`/`calloc`/`realloc`/`aligned_alloc` as function-pointer values | ✓ | Taking one of these by name and calling it indirectly (e.g. `void (*fp)(void*) = free; fp(p);`, or passing it as a callback — `tss_create(&key, free)` is a common idiom) gets the same VM-heap-aware behavior as a direct call, matching the `MALC`/`MFRE`/`CALC`/`REALC`/`MALCA` opcodes' semantics exactly |
| `quick_exit` / `at_quick_exit` | ✓ | |
| `timespec_get` | ✓ | `TIME_UTC` |

#### C17 / C18

C17 is a bug-fix release — no new language features or library functions were added. All C11 coverage figures apply.

| Change | Status | Notes |
|---|---|---|
| Removes `gets` | ✓ | `gets` is not registered in CCCC's stdlib |
| Deprecates `ATOMIC_VAR_INIT` | ✓ | `ATOMIC_VAR_INIT(value)` expands to `(value)`, gated to `__STDC_VERSION__ <= 201710L` — undefined under cccc's default C23, matching how glibc/clang gate it and how a real C23 compiler behaves |
| Clarifies undefined behaviour | N/A | Semantic, not syntactic |

#### C23

| Header / Function | Status | Notes |
|---|---|---|
| `<stdbit.h>` | ✓ | All 14 operations (`leading/trailing zeros/ones`, `count ones/zeros`, `bit_width`, `has_single_bit`, `bit_floor`, `bit_ceil`, `first_leading/trailing one/zero`) for all 5 width suffixes (`_uc`/`_us`/`_ui`/`_ul`/`_ull`); `_Generic` dispatch macros; `__STDC_ENDIAN_*` macros |
| `<stdckdint.h>` — checked integer arithmetic | ✓ | `ckd_add`/`ckd_sub`/`ckd_mul` via `__builtin_*_overflow` |
| `memset_explicit` | ✓ | |
| `memchr` | ✓ | |
| `memalignment` | ✓ | |
| `free_sized` / `free_aligned_sized` | ✓ | Conforming thin wrappers over `free` |
| `timegm` | ✓ | |
| `unreachable()` macro | ✓ | `<stddef.h>`, expands to `__builtin_unreachable()` |
| `strtol`/`strtoll`/`strtoul`/`strtoull` `0b`/`0B` binary prefix | ✓ | Accepted with base `0` or base `2` |
| `nullptr_t` (`<stddef.h>`) | ✓ | Defined as `typeof(nullptr)` |
| `bool`/`true`/`false` (`<stdbool.h>`) | ✓ | Real keywords in C23; `<stdbool.h>`'s macros are gated to pre-C23 modes, `__bool_true_false_are_defined` still set |
| `exp10`, `sinpi`/`cospi`/`tanpi`, `asinpi`/`acospi`/`atanpi`/`atan2pi`, `exp2m1`/`exp10m1`/`log2p1`/`log10p1`/`logp1`/`rsqrt`/`powr`/`pown`/`rootn`/`compoundn` (+ `f`/`l`) | ✓ | `double`/`float`/`long double` variants all correct (the float-FFI limitation this table used to note, is resolved) |
| `mbrtoc8`, `c8rtomb` (`<uchar.h>`) | ✓ | Full incremental state machine per §7.31.1 (one `char8_t` per call, `(size_t)-3` queued-byte convention) |
| `printf`/`scanf` family `%b`/`%B` (binary integer) specifier | ✓ | macOS / glibc < 2.35: handled by the custom `format_printf.c`/`format_scanf.c` engines; glibc 2.35+ uses the native host implementation for `printf`; glibc's `scanf` has no `%B` conversion specifier at all (only lowercase `%b`, carried since 2.38), a permanent platform gap on that one case |
| IEC 60559:2020 interchange functions (`<math.h>`) | ✓ | `fmaximum`/`fminimum`/`fmaximum_num`/`fminimum_num`/`fmaximum_mag`/`fminimum_mag`/`fmaximum_mag_num`/`fminimum_mag_num`, `totalorder`/`totalordermag`, `canonicalize`, `getpayload`/`setpayload`/`setpayloadsig`, `llogb`, `fromfp`/`ufromfp`/`fromfpx`/`ufromfpx`, `issignaling`/`iseqsig`/`iscanonical` (`double`/`float`/`long double` where applicable); implemented in cccc, not FFI (Darwin's libm has none of `totalorder`, `fromfp`/`ufromfp`, `getpayload`/`setpayload`, or `llogb`; glibc only gained `fmaximum`/`fminimum` in 2.35). [^n29] |

---

### Comptime Headers

| Header | Loaded | Provides |
|---|---|---|
| `reflection.h` | `#include <cccc/reflection.h>` | Reflection and AST-building API, see [macros.md](macros.md) |
`reflection.h` is private: user source cannot `#include` it.

---

### Dynamic Loading

| Header | Status | Notes |
|---|---|---|
| `<dlfcn.h>` | ✓ | VM-managed dynamic loading (`dlopen`, `dlsym`, `dlclose`, `dlerror`); `dlsym` function symbols are callable through typed function pointers, including [by-value structs](ffi.md#by-value-structs). [^n33] |

---

### Shim Implementations

Some C standard library functions are not available (or not correctly implemented) in the host libc on all supported platforms. CCCC provides software shims for these, registered in `src/stdlib/`. Platform guards (`#ifdef __APPLE__`, glibc version checks, etc.) should be used so that platforms with native support bypass the shim.

This table tracks shims that **reimplement** a standard function — not ABI-compatibility wrappers that only fix calling-convention issues. Remove a row when all supported platforms have a working native implementation.

| Function(s) | Source file | Reason for shim | Native availability | Removal condition |
|---|---|---|---|---|
| `memset_explicit` | `c23_mem/runtime.c` | C23 addition; macOS lacks it | glibc 2.43+, macOS absent | When macOS adds it and glibc 2.43 is the minimum |
| `aligned_alloc` | `stdlib.c` | macOS before 10.15 lacked `aligned_alloc`; shimmed via the host aligned allocation | macOS 10.15+, glibc 2.16+ | Already available on current macOS; shim is a safe no-op candidate |
| `free_sized`, `free_aligned_sized` | `c23_mem/runtime.c` | C23 addition; macOS lacks them | glibc 2.43+, macOS absent | When macOS adds them and glibc 2.43 is the minimum |
| `memalignment` | `c23_mem/runtime.c` | C23 addition; macOS lacks it | glibc 2.43+, macOS absent | When macOS adds it and glibc 2.43 is the minimum |
| `strtol`, `strtoll`, `strtoul`, `strtoull`, `strtoimax`, `strtoumax` | `c23_strtol/runtime.c` | C23 adds `0b`/`0B` binary prefix for base 0/2 | glibc 2.38+, macOS absent | When macOS adds it and glibc 2.38 is the minimum |
| `wcstol`, `wcstoll`, `wcstoul`, `wcstoull`, `wcstoimax`, `wcstoumax` | `c23_wcstol/runtime.c` | C23 adds the `0b`/`0B` prefix for base 0/2 | glibc 2.38+, macOS absent | When macOS adds it and glibc 2.38 is the minimum |
| `mbrtoc16`, `c16rtomb` | `wide.c` | macOS lacks `<uchar.h>`; shimmed via `mbrtowc`/`wcrtomb` with `wchar_t` cast | glibc 2.16+, macOS absent | When macOS SDK adds `<uchar.h>` |
| `mbrtoc32`, `c32rtomb` | `wide.c` | Same as above; assumes UCS-4 = UTF-32 on all platforms | glibc 2.16+, macOS absent | When macOS SDK adds `<uchar.h>` |
| `mbrtoc8`, `c8rtomb` | `wide.c` | C23 `<uchar.h>` addition; absent on macOS, glibc < 2.36 | glibc 2.36+ | When macOS SDK adds `mbrtoc8`/`c8rtomb` |
| `exp2m1`, `exp10m1`, `log2p1`, `log10p1`, `logp1`, `rsqrt`, `powr`, `pown`, `rootn`, `compoundn` (+ `f`/`l`) | `c23_math/runtime.c` | C23 additions; macOS has none, glibc has them from 2.40 (`exp2m1` and the `*p1` forms) and 2.41 (the rest), under feature macros | Built on `expm1`/`log1p`/`pow` through `__builtin_*`; the `f` variants round the `double` result and the `l` variants compute in `double` | When every supported libm declares them |
| `exp10`, `exp10f`, `exp10l` | `c23_math/runtime.c` | C23 addition; not declared in `<math.h>` on any platform | macOS: wraps private `__exp10`/`__exp10f` (10.9+); glibc: real libm symbols, declared manually; `exp10l` is a double-precision shim (see note below) | When a platform's `<math.h>` declares `exp10`/`exp10f`/`exp10l` directly |
| `sinpi`, `cospi`, `tanpi` (+ `f`/`l`), `asinpi`, `acospi`, `atanpi`, `atan2pi` (+ `f`/`l`) | `c23_math/runtime.c` | C23 pi-trig family; absent from macOS's public libm and from glibc before 2.41 | macOS: `sinpi`/`cospi`/`tanpi` (+`f`) wrap private `__sinpi`/`__cospi`/`__tanpi`; elsewhere `sinpi`/`cospi`/`tanpi` use exact integer/half-integer special-casing; `l` variants are double-precision shims (see note below) | When every supported host's `<math.h>` declares these directly |
| `printf`, `fprintf`, `sprintf`, `snprintf`, `vprintf`, `vfprintf`, `vsprintf`, `vsnprintf`, `scanf`, `fscanf`, `sscanf`, `vscanf`, `vfscanf`, `vsscanf` | `format_printf.c`, `format_scanf.c` (+ vendored `stb_sprintf.h`) | C23 `%b`/`%B` (binary integer) conversion specifier; host libc treats `%b` as unknown on macOS (`printf` prints literal `b`, `sscanf` fails to match) and on glibc < 2.35; glibc's `scanf` (any version) has no `%B` conversion specifier at all, only lowercase `%b` | glibc 2.35+ for `printf`/lowercase `scanf %b` | Not removable for glibc `scanf %B` -- glibc has never implemented it and there is no version to wait for; permanent platform gap, same disposition as the rest of this table |

> **Design note — `long double` math functions:** The VM always computes
> `long double` arithmetic at `double` *precision* (53-bit mantissa,
> `LDBL_MANT_DIG == DBL_MANT_DIG`), on every platform CCCC supports -- this
> is deliberately unchanged by, and orthogonal to, `sizeof(long double)`
> itself, which is platform-conditional (8 bytes on macOS
> arm64, matching the host's own `long double == double`; 16 bytes
> everywhere else, matching each host's storage size, with the extra bytes
> still computed at double precision inside). `__SIZEOF_LONG_DOUBLE__`
> mirrors that same split. All `...l` math functions (e.g. `sqrtl`, `sinl`,
> `exp10l`) are therefore registered as double-precision bindings — either
> repointed to the corresponding `double` libc symbol or wrapped in a thin
> double-precision shim. This is correct for all existing tests and avoids a
> host-ABI mismatch on Linux/aarch64 where the native `long double` is
> 128-bit. The same applies
> on the **return** side: `strtold`/`wcstold` — the only registered functions
> that genuinely return a host `long double` — bind through a shim that
> narrows the result to `double` in C, so libffi is never told to read a
> `long double` return register that the VM has no slot for
>. No FFI entry uses a
> `long double` return type.
>
> A `long double` in the **variadic tail** of an FFI call is the one place
> the host representation matters: it is widened from the VM's 8-byte
> double to a real host `long double` (`ffi_type_longdouble`) at the call
> boundary, so `printf("%Lf", x)` reads the right slot width whether the
> formatter is host libc or CCCC's own stb engine
>. The value itself is
> still only `double`-precise. A `long double` in a **fixed** parameter
> position keeps the plain double binding above — a fixed `...l` parameter
> and a variadic `%Lf` argument are handled differently on purpose. The
> `scanf` side stores `%Lf` results as a flat `double` for the same
> reason (the VM reads the object back with an 8-byte load).

[^libm-fold]: Arguments are evaluated as `double`, so a `long double` argument folds at double precision.

[^n1]: Where gcc and clang genuinely disagree — a *top-level* `_Atomic`, an array element's `_Atomic`, a function type's own return-type `const`/`volatile` — cccc takes the clang reading for `__builtin_types_compatible_p` (`_Atomic int` / `int` → `0`) and drops a function type's own return-type qualifiers. See [types.md](types.md).
[^n2]: `expr` is **not** evaluated (matches `sizeof`/gcc semantics) — only its type is used
[^n3]: The value is a VM bytecode offset (`Pc`/`uint32_t`) cast to `void*`, **not** a host machine address — unlike `__builtin_frame_address`, which returns a real `bp` pointer. Returns `NULL` past the outermost frame. Implemented via the `RETADDR` VM opcode, which walks the saved-bp chain with runtime bounds-checking. **CALLT interaction**: when a function is reached via a tail call (`CALLT`, unconditional), the intermediate frame has been unwound; `__builtin_return_address(0)` therefore returns the *original caller's* address, not the address of the tail-call site. See [native.md](native.md) for the tail-call divergence under a native build.
[^n4]: Returns `NULL` if `pc` is `NULL` or outside all known function ranges. Works in all builds — does **not** require `cccc debug`. **VM only**: a hard error under a native build/`--emit=expanded`/`--emit=lowered` — see [Serialized-output divergences](native-differences.md#behaviour-differences).
[^n5]: On success sets `*file` (a `const char*` pointing into the VM's internal table) and `*line`, and returns `1`. On failure (unknown pc or source map not populated) sets `*file = NULL`, `*line = 0`, and returns `0`. Requires the program to have been compiled with `-g`; without it this always returns `0`. Use together with `__builtin_return_address` for a full symbolization pipeline. **VM only**: a hard error under a native build/`--emit=expanded`/`--emit=lowered` — see [Serialized-output divergences](native-differences.md#behaviour-differences).
[^n6]: Returns exact remaining byte count for `type` 0–3 (bit 0: whole object vs nearest subobject; bit 1: max vs min fallback). Ternary expressions (`cond ? a : b`) are resolved by computing the size for each branch independently and returning the larger (type 0/1) or smaller (type 2/3). Union member accesses report the whole-union size for `type` 0/2 and the specific member size for `type` 1/3. **Members of an unknown object**: for `type` 1/3 a member named in the expression bounds the answer even when its object is unknown — `__builtin_object_size(p->buf + 1, 1)` is `sizeof p->buf - 1` for any `p`. The last array member of a struct counts as a flexible array and bounds nothing. **Heap allocations**: a pointer initialized directly from a call to a function declared `__attribute__((alloc_size(...)))` (see [attributes.md](attributes.md)) with compile-time constant size argument(s) resolves to the real allocation size, *provided* the pointer is never reassigned or has its address taken anywhere in the enclosing function — this is checked across the whole function body (including loop back-edges) before the query is resolved, so it can't fold a stale size for a pointer that is reassigned later in the source. Recognition is attribute-driven, not name-based: libc's `malloc`/`calloc`/`realloc`/`aligned_alloc` self-describe via `alloc_size` in `include/stdlib.h`, and any annotated custom allocator (e.g. an arena/pool wrapper) participates the same way — a function that merely shares an allocator's name but carries no attribute is correctly left untracked. **Members of a heap struct**: `__builtin_object_size(f->d, 0)`, `&f->n` and `&f->d[3]` on an alloc-tracked `f` resolve to the allocation size minus the member's offset, so a flexible array member of `malloc(sizeof *f + 20)` reports `20`. A subobject query (`type` 1/3) is bounded by the member (`&f->n` gives `4`), except for a trailing array, which counts as flexible and reports the remaining allocation; a member reached through a derived variable (`char *q = f->d;`) stays unresolved. **Interior heap pointers**: an offset written inline in the builtin's argument, e.g. `__builtin_object_size(p + 32, 0)`, resolves to `alloc_size - 32` when the offset is a compile-time constant and `p` is an alloc-tracked, unpoisoned base pointer — the offset rides the same deferred reassignment/address-of poisoning check as the base pointer itself, so it stays sound across later reassignment (including loop back-edges). The same tracking extends to an interior pointer captured in an intermediate variable, e.g. `char *q = p + 32;` followed by `__builtin_object_size(q, 0)` — `q` records a link to its base pointer and offset at declaration time (chains of such derivations, e.g. a further `char *r = q + 8;`, are followed transitively), and the whole chain must be unpoisoned (every pointer in it single-assignment and never address-taken, for the *entire* enclosing function — including a reassignment of the base pointer that happens *before* the derived variable's own declaration) for the query to resolve; any poisoning anywhere in the chain — of the derived variable itself or of any ancestor it was derived from — keeps it conservative. A **statically-sized array** is also a valid derivation base, without the same-function restriction that applies to a heap base (an array's size is fixed at declaration and its name is never reassignable, so there is nothing to poison against): `char buf[64]; char *q = buf + 8;` followed by `__builtin_object_size(q, 0)` resolves to `56`, the same answer the direct form `__builtin_object_size(buf + 8, 0)` already gave — a VLA base, having no compile-time size, is excluded. Constant pointer **subtraction** is peeled the same way addition is, both written inline (`__builtin_object_size(buf + 16 - 4, 0)`) and through a derived variable — including a subtraction that goes negative *relative to an intermediate variable* while still resolving to a valid, non-negative offset from the true root object (`char *q = p + 64; __builtin_object_size(q - 16, 0)` is `16` bytes before `q` but `48` bytes into the underlying allocation, and resolves to `80`); only a subtraction that goes negative relative to the *root* object falls back conservatively. `ptr - ptr` (element-count subtraction) is never mistaken for a pointer offset. An offset past the end of the allocation falls back to the conservative default rather than clamping to 0. Any other pattern (non-constant size or offset, reassignment, `&ptr`, an allocator with no `alloc_size` attribute) falls back conservatively to `(size_t)-1` (type 0/1) or `0` (type 2/3).
[^n7]: The VM heap (`-fno-vm-heap`, on by default) must be active for `malloc`/`calloc`/`realloc` to route through it; `alloca`/VLA always do. **Stack**: a stack array/struct/union whose address reaches the builtin through an opaque pointer (e.g. a function parameter) has no recorded extent and gives the conservative value. The `type` argument has the same bit encoding as `__builtin_object_size`. **Subobjects**: for `type` 1/3, when the expression names a member (`p->buf`, `&p->in.x`, `&p->buf[i]`), the result is the smaller of what is left of the object and what is left of that member — an index past the member gives `0`, and an unknown object gives the member's remainder. The last array member of a struct counts as a flexible array and is bounded only by the object. A pointer that no longer carries the member access (`char *q = p->buf;` passed to another function) is bounded by the whole object. **Limitations**: pointers past the end of the requested allocation (e.g. into 8-byte alignment padding), and any pointer whose provenance cannot be resolved, fall back to the conservative value.
[^n9]: `EILSEQ` is the one code whose value differs between macOS (92) and Linux (84); `init_errno_macros()` in `src/core/preprocess.c` injects it from the host `<errno.h>` this binary was compiled against.
[^n10]: `LDBL_* == DBL_*` is deliberate and accurate, not a bug -- the VM always computes `long double` arithmetic as a plain 64-bit `double` (`LDBL_MANT_DIG` is genuinely 53 on every platform CCCC supports), a *precision* choice tracked separately from `sizeof(long double)`/`_Alignof(long double)`, which is platform-conditional (8/8 on macOS arm64, matching the host's own `long double == double`; 16/16 everywhere else, matching each host's storage size even though CCCC's own precision inside that wider storage stays double, see the design note near this table's bottom); full C11 (`DECIMAL_DIG`, `FLT_EVAL_METHOD`, `*_HAS_SUBNORM`, `*_TRUE_MIN`, `*_DECIMAL_DIG`) and C23 (`*_NORM_MAX`, `*_SNAN`) macro set.
[^n11]: `MB_LEN_MAX` is `16`, sized to cover every supported host's own value rather than any CCCC-internal multibyte behavior: `mblen`/`mbtowc`/`wctomb`/`mbstowcs`/`wcstombs` (`<stdlib.h>`) are real host FFI passthroughs (`src/stdlib/stdlib.c`), so a guest `char buf[MB_LEN_MAX]` is handed straight to the host's own libc function, which can write up to the host's own `MB_CUR_MAX` bytes into it -- undersizing would be a guest buffer overrun, the same soundness class as `jmp_buf`'s sizing (`include/setjmp.h`). Measured directly: macOS (both arches) `MB_LEN_MAX == 6`, glibc (both arches) `== 16`. `limits.h` is not on `is_compiler_owned_header`, so under a native build/`--emit=expanded`/`--emit=lowered` the auto-captured `#include <limits.h>` replays verbatim and resolves to the *host*'s own header rather than this one (same as any ordinary header, see `docs/headers.md`) -- consistent for `CHAR_MIN`/`CHAR_MAX` given the `-fsigned-char` forwarding above, but `MB_LEN_MAX` then reflects whichever host is compiling, not this table's value.
[^n12]: The canonical-numbering translation is reproduced under a native build via a renamed, translating `__cccc_native_setlocale` wrapper (`serialize_canonical_const_shims`, `src/core/serialize_shims.c`).
[^n16]: `jmp_buf` is `long long[40]` (320 bytes) — a fixed-size VM-only layout, but sized to cover every supported host's own real `jmp_buf` too (measured: macOS arm64 192B, macOS x86_64 148B, glibc x86_64 200B, glibc aarch64 312B). Under a native build, `setjmp`/`longjmp`/`_setjmp`/`_longjmp` all lower to calls to the real host's `_setjmp`/`_longjmp` (plain `extern`-declared functions on every supported host, unlike `setjmp` itself, a macro on glibc) against that same CCCC-sized storage — never the host's own `jmp_buf` type (a `jmp_buf` array, pointer or cast is spelled `long long[40]`), so a guest-folded `sizeof(jmp_buf)`/`offsetof` stays correct on both sides. The synthesized `_setjmp` declaration carries `__attribute__((returns_twice))` so the host `cc` does not miscompile non-volatile locals kept live across a native `setjmp`. On the VM, `longjmp`/`_longjmp` (like `signal`, `raise` and the `<dlfcn.h>` functions) can be stored in a function pointer; taking the address of `setjmp`/`_setjmp` is a compile error
[^n17]: `signal`/`raise` are VM-managed (VSIGNAL/VRAISE opcodes). Handlers run from the dispatch loop, never native signal context. An async signal can land between any two bytecode instructions: the dispatch loop snapshots the interrupted code's register file and restores it once the handler returns, so a value live in a register across a bytecode loop survives delivery. The macOS crash dispatcher preserves guest dispositions while trapping default `SIGSEGV`/`SIGBUS`/`SIGFPE`/`SIGILL`/`SIGABRT` into an interactive debugger. `raise(SIGTRAP)` under `cccc debug` breaks into the debugger.
[^n19]: `va_start` finds the variadic tail from the enclosing function's named-parameter count (resolved in codegen, `ND_VA_NAMED_COUNT`), not from the address of `last`, so `last` may be omitted and is never evaluated. Under a native build the one-argument form prints as `va_start(ap)`. `struct va_list`'s real fields total 24 bytes but the type is padded to 64 (a trailing `char __reserved[40]`), sized to cover every supported host's own real `va_list` too (measured: macOS arm64 8B, macOS x86_64 24B, glibc x86_64 32B, glibc aarch64 32B) so a guest-folded `sizeof(va_list)`/`offsetof` stays correct even though a native build replays the user's own `#include <stdarg.h>` verbatim, which resolves to the real host header at native-compile time (same soundness class as `<setjmp.h>`'s `jmp_buf` below). Under a native build, `va_start`/`va_arg`/`va_copy`/`va_end` all print as the real host `<stdarg.h>` call form instead of CCCC's own VM-ABI expansion: each macro wraps its existing (unchanged) VM-ABI impl as the trailing argument to an internal `__cccc_va_start`/`_arg`/`_copy`/`_end` builtin, which parses `ap`/`last`/`type`/`src` a second, independent time purely to stamp them onto the returned impl node as serializer annotation (`Node.va_form`) -- VM codegen/comptime/reflection/inlining see byte-identical AST throughout; only the serializer reads the annotation. A `va_arg(ap, T)` whose `T` is a promotable type (`float`, or any integer type narrower than `int`) prints the promoted type instead (`double`, `int`) -- a real host compiler's own `<stdarg.h>` diagnoses the unpromoted spelling as UB ("second argument to `va_arg` is of promotable type ..."), even though CCCC's own VM-ABI read (which always reads a full 8-byte slot regardless of the requested width) is unaffected either way. **Forwarded `va_list` parameters:** a `va_list` forwarded as an ordinary function parameter (`void helper(int n, va_list ap)`) used to silently disagree between VM and native on Linux specifically -- glibc's real `va_list` is an array type, which decays to a pointer in parameter position (C17 6.7.6.3p7), so `helper` advancing its own `ap` also advanced the caller's list on glibc; CCCC's own `va_list` is a struct, passed genuinely by value (every struct/union-by-value parameter gets a prologue copy, this one included), matching macOS's real `va_list` (a bare `char *`, also by value) but not glibc's aliasing behavior. Fixed with a callee-side `va_copy` shim (`serialize_function_signature`/`serialize_function`, `src/core/serialize_decl.c`): a `va_list` parameter is emitted under a synthesized name (`__cccc_va_param_<name>`) and the function body's own top gets an injected `va_list <name>; va_copy(<name>, __cccc_va_param_<name>);`, so every body reference (unchanged, still the original name) reads a genuinely independent copy on every host, restoring the VM's own by-value semantics. The parameter's *type* is untouched, so address-taken calls and calls through function pointers are unaffected. **Host `v*` functions:** the same copy does not exist for a `va_list` passed to a host libc `v*`-family function (`vprintf`/`vsnprintf`/`vfprintf`/`vsscanf`/...) -- checked directly before building on it: a struct/union by-value argument reaches an FFI cfunc by the *caller's own address*, and unlike a CCCC-emitted callee (which gets a genuine prologue copy), the VM's own `v*`-family FFI wrappers (`src/stdlib/format_printf.c`/`format_scanf.c`/`stdio.c`) had no such copy -- they extracted arguments straight out of the caller's own `va_list` struct in place, silently advancing it, on the VM on *every* host (this had nothing to do with glibc's array-decay quirk; it reproduced on macOS too). Fixed on the VM side by `CCCC_VA_LOCAL` (`src/stdlib/va_ffi_helper.h`), a snapshot-before-extract macro used at all twelve wrapper sites, so extraction always advances a local copy, never the caller's own storage. Separately, a native build's own real glibc `va_list` genuinely does alias the caller's storage when passed to *any* function taking a `va_list` parameter, host libc's own `v*`-family included (the shape described above, just for a callee CCCC never emits a prologue for) -- fixed by wrapping any call passing a `va_list`-typed argument in a `va_copy`'d statement expression at the call site itself (`serialize_expr`'s `ND_FUNCALL` case, `src/core/serialize_expr.c`), deliberately not narrowed to bodiless (host-libc-only) callees so an indirect call through a function pointer is covered too; harmless when the callee is itself a CCCC-emitted function with its own shim, since copying an already-independent copy changes nothing observable. Confirmed clean on all three quadrants (macOS arm64, glibc x86_64, glibc aarch64) including the canonical "measure then format" idiom (`vsnprintf(NULL, 0, ...)` then `vsnprintf(buf, n, ...)` off the same `va_list`, no re-`va_start`) -- see `tests/test_serialize_va_list_libc.c`.
[^n21]: CCCC never calls `setlocale()` itself, and the guest's own `setlocale`/`mblen`/`mbtowc`/`wctomb`/`mbstowcs`/`wcstombs` are all real host FFI passthroughs, so the host process's locale already is the guest's -- no separate locale model needed. Under a native build, the shim reads the host's own internal accessor directly (glibc: `__ctype_get_mb_cur_max()`, a function call; macOS: `__mb_cur_max`, a plain global) rather than resolving it by replaying a second `#include <stdlib.h>` -- an `#include_next` hand-off was tried first (the `<stdio.h>`/`<errno.h>`/`<fenv.h>`/`<math.h>` pattern) but chased the real host's own `<stdlib.h>` chain deep enough to hit a second, unrelated instance of `<setjmp.h>`'s own `-I./include`-shadowing hazard with no clean stopping point, so `<stdlib.h>` itself stays a plain, non-hand-off bundled header like before.
[^n22]: `strpbrk` added in C23. `memchr` returns `void *` (no const dispatch — accepts any pointer type). `strspn`, `strcspn`, `strcoll` are registered VM cfuncs but had no `<string.h>` declaration at all, found auditing `tests/test_minilua.c` -- harmless on the VM itself (registration alone is enough to call them), but a hard compile error under a native build's `-I./include` forwarding, where the real host `cc` sees only an implicit declaration (a C99+ error) or nothing. Fixed. `strtok` itself was declared here but had been left unregistered, so a guest that called it compiled and then failed at run time — now fixed.
[^n24]: The complex functions are host libm calls behind pointer-in, pointer-out wrappers; `long double` variants compute in `double`, as the other `l` math functions do. A complex argument to a variadic host function (`printf("%f", z)`) is an error. Under a native build the macros' `__cccc_*` builtin targets are synthesized as host-side static inline definitions whenever a captured include resolves to the bundled header or any complex-typed object is reachable — spelled `creal/cimag/conj/CMPLX/I` calls round-trip instead of dying on undeclared identifiers
[^n25]: `#pragma STDC FENV_ACCESS` / `FP_CONTRACT` are accepted and ignored (no scoped in-source toggle). Neither the VM nor a native build contracts `a*b+c` (`-ffp-contract=off`). Float-to-integer conversion (`(long long)some_double`, both explicit casts and implicit ones from constant folding) is defined and saturating rather than a bare UB host cast: NaN → 0, out-of-range → `LLONG_MIN`/`LLONG_MAX` matching the sign, `FE_INVALID` raised in all three cases; a cast to an *unsigned* 64-bit destination (`(unsigned long long)some_double`) saturates against its own `[0, 2^64)` range instead (NaN → 0, ≥2⁶⁴ → `ULLONG_MAX`, ≤-1 → `0`, `FE_INVALID` raised in all three — but a value in `(-1, 0)` truncates to `0` with no exception, since that's a well-defined conversion). The reverse direction (`(double)some_u64`) also converts unsigned 64-bit sources correctly rather than reinterpreting the register as signed. This is a VM/a native build parity guarantee, not just a VM one: every real-floating → non-floating `ND_CAST` serializes as a call to one of four on-demand helpers (`__cccc_f2i64`/`__cccc_f2i64_f32`/`__cccc_f2u64`/`__cccc_f2u64_f32`, `serialize_synth_f2i_helpers`, `src/core/serialize_program.c`) that are near-verbatim ports of the VM's own `cccc_f64_to_i64`/etc (`src/core/bytecode.h`), rather than a bare native cast — needed because a real host compiler's own lowering isn't merely "implementation-defined" here but actively wrong on x86_64: clang/GCC's common branchless `double`/`float` → `uint64` sequence spuriously raises `FE_INVALID` even for a value proven in `[0, 2^64)` (measured directly; aarch64's `FCVTZU` has no such issue)
[^n26]: `atomic_thread_fence`/`atomic_signal_fence` honour `order` under a native build: a constant order serializes as its symbolic `__ATOMIC_*` name under a native build, a non-constant one passes through verbatim (C11 specifies these as ordinary functions, so a runtime `order` is conforming). Under the VM both are no-ops with no opcode at all, since the GIL already serializes every guest memory access
[^n27]: `tss_create` destructors run when the owning thread exits (up to `TSS_DTOR_ITERATIONS` re-checks per C11 7.26.1p7); a plain `return` from `main()` does not run them (matching glibc), but an explicit `thrd_exit()` call on the main thread does. Round-trips under a native build/`--emit=expanded`/`--emit=lowered` too — see [Serialized-output divergences](native-differences.md#behaviour-differences) for the shim's shape
[^n28]: Round-trips under a native build too, including on a host with no real symbols at all (Darwin) — see [Serialized-output divergences](native-differences.md#behaviour-differences) for the shim's shape
[^n29]: `setpayload`/`setpayloadf`/`setpayloadl`/`setpayloadsig`/`setpayloadsigf`/`setpayloadsigl` zero the destination on failure (a payload that doesn't fit, or a zero payload for the signaling form, which would otherwise be +Inf) — matching the documented `setpayload(3)` contract, not left untouched. A native build output carries the same implementations ([native.md](native-differences.md#behaviour-differences)) The `long double` forms of `getpayload`, `setpayload`, `setpayloadsig`, `totalorder`, `totalordermag` and `canonicalize` read and write the host's own `long double` encoding there (binary128 on Linux aarch64, x87 on x86_64). A payload must be at most 2^51 − 1, as for `double`.
[^n33]: `dlclose` refuses to close a handle with any still-"live" `dlsym`'d symbol (`live_symbol_count`, `src/core/vm.c`) -- and that count is never decremented, so once a handle has had any symbol resolved through it, it can never be closed. Serializes under a native build/`--emit=expanded`/`--emit=lowered` too via a registry shim reproducing this exact policy rather than forwarding to the host's libdl -- see [Serialized-output divergences](native-differences.md#behaviour-differences) for the shim's shape. `include/dlfcn.h`'s `RTLD_*` values are derived from the real host `<dlfcn.h>` this `cccc` binary was built against rather than hand-transcribed, so `mode` being passed through to the host `dlopen()` unchanged is correct on every platform, VM and native alike. The `dlsym` pseudo-handles (`RTLD_NEXT`/`RTLD_DEFAULT`/`RTLD_SELF`/`RTLD_MAIN_ONLY`) are deliberately not provided, since `dlsym`'s handle argument is resolved through CCCC's own registry, not a raw host handle
