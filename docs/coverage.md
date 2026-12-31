# C Language Coverage

Conformance status for each C standard, plus GNU and Microsoft extension
syntaxes that CCCC accepts, and attribute syntax support. Intended as a
reference for `--std` flag work and as a checklist of what is currently
parsed vs. what is semantically honoured. Standard library and
`__builtin_*` coverage lives in [stdlib.md](stdlib.md); how this language
surface is lowered (or refused) under a native build lives in
[native.md](native.md).

| Status | Meaning |
|---|---|
| ✓ | Fully supported |
| ~ | Partial — accepted by the compiler but behaviour is incomplete or approximated |
| ✗ | Not supported |

---

## Runtime Threading

See [threading.md](threading.md). Per-feature rows are below and in [stdlib.md](stdlib.md).

---

## C89 / C90

| Feature | Status | Notes |
|---|---|---|
| `char`, `short`, `int`, `long`, `float`, `double` | ✓ | |
| `unsigned` integer variants | ✓ | |
| `void` | ✓ | |
| Pointers — declaration, `*`, `&`, arithmetic | ✓ | |
| Arrays — fixed-size, multidimensional, initialisation | ✓ | `&a` on a fixed-size array has the standard (non-decayed) type `T (*)[N]`, so `&a + 1` strides the whole array, not one element — mirroring the VLA `&v` shape below. [^n1] |
| Structs — declaration, member access, nested | ✓ | |
| Unions | ✓ | |
| Enums — explicit values, use in expressions and switch | ✓ | |
| Bitfields — signed/unsigned, read-modify-write | ✓ | Bit packing within a struct is always compact (a member starts at the next free bit, crossing into a new storage unit only when it wouldn't fit in the current one, and never in a `packed` or `#pragma pack` struct), and a member directly following a bit-field run — bit-field or not, including a flexible array member — always starts on the next whole byte, never mid-byte. [^n2] |
| Bit-fields in arithmetic | ✓ | One narrower than 32 bits promotes to `int`, also as the value of an assignment, `++`, `--`, comma or statement expression. One wider than 32 bits keeps its declared type, as in clang; gcc types it by its width. `&`, `sizeof`, `_Alignof` and `typeof` refuse a bit-field. |
| `typedef` — including function pointer typedefs | ✓ | |
| All arithmetic, bitwise, comparison, logical operators | ✓ | |
| Assignment operators (`+=`, `<<=`, etc.) | ✓ | |
| Increment/decrement `++` `--` prefix and postfix | ✓ | |
| Ternary `? :` | ✓ | |
| Comma operator `,` | ✓ | |
| `sizeof` | ✓ | Compile-time for all types |
| Explicit cast expressions | ✓ | |
| `if` / `else` | ✓ | |
| `for`, `while`, `do`-`while` | ✓ | |
| `switch` / `case` / `default` | ✓ | On any integer type, `__int128` and wide `_BitInt` included; a label fits in 128 bits. Duplicate/overlapping `case` values and multiple `default:` labels in one switch are compile errors |
| `break`, `continue`, `return` | ✓ | |
| `goto` and labels | ✓ | |
| Function declarations and definitions | ✓ | |
| Recursive functions | ✓ | |
| Function pointers — declaration, call, assignment | ✓ | |
| `extern` linkage | ✓ | Every redeclaration of the same global variable within a translation unit canonicalizes onto a single object, and offsets are shared across translation units at link time -- an `extern` declared, referenced, but never anywhere-defined global is a hard `undefined global: <name>` compile error, mirroring the existing `undefined function: <name>` check; suppressed (not deferred) under `-c`/`--link`, since there is no name-based data relocation mechanism for globals. The exception is a global bound to host storage with `cc_register_cdata` (the standard streams), which resolves to the host object |
| `static` — locals, globals, functions | ✓ | |
| `const` | ✓ | |
| `volatile` | ✓ | Volatile locals routed via generic LDR/STR (watchpoint-safe, C11 §6.7.3p7) |
| `register` | ~ | Parsed and accepted; ignored |
| `auto` (storage class) | ✓ | Beside a type (`auto int x`) it has no effect; without one it [infers the type](types.md#inferred-declarations) in C23 |
| String literals and concatenation | ✓ | |
| `L"..."` wide string literals | ✓ | Parsed; stored as UTF-32 |
| `L'...'` wide character literals | ✓ | |
| K&R-style function definitions | ✓ | One declaration may name several parameters. Arguments arrive after the default promotions (`float` as `double`, narrow integers as `int`) and are narrowed on entry |
| Trigraphs | ✗ | Removed in C23; intentionally not supported |
| Digraphs (`<:` `:>` `<%` `%>` `%:` `%:%:`) | ✓ | Equivalent to `[` `]` `{` `}` `#` `##` (C23 §6.4.6); original spelling preserved during stringification |
| `#include`, `#define`, `#undef` | ✓ | `#include` also accepts URLs (`#include <https://...>`) in curl-enabled builds (optional, `CCCC_HAS_CURL=1`), fetched into a cache (`--url-cache-dir`) that also mirrors each fetch under a URL-shaped path so the raw directive resolves anywhere in the include graph; under a native build/`--emit=expanded`/`--emit=lowered` a captured top-level URL `#include` additionally replays as an `#include` of its resolved cache path — see [headers.md](headers-native.md#url-includes) |
| `#ifdef`, `#ifndef`, `#if`, `#elif`, `#else`, `#endif` | ✓ | |
| `#pragma cccc comptime`/`shared`/`emit` blocks | ✓ | Directives in a block reach the comptime pass, both contexts or generated output only |
| User-defined pragmas | ✓ | [macros-pragmas.md](macros-pragmas.md) |
| `#error` | ✓ | |
| `#line` | ✓ | Renames and renumbers what follows in diagnostics and `__LINE__`; an unclosed comment is reported at its physical line |
| Object-like and function-like macros | ✓ | |
| Macro stringification `#` and token-pasting `##` | ✓ | |
| Forward declarations and incomplete types | ✓ | A lone `struct S;` / `union S;` declares `S` in the current scope, shadowing an outer tag (C11 §6.7.2.3p7) |
| Multiple translation units / linker | ✓ | |

---

## C99

Supported C99, C11, and C23 language features may also be accepted as
extensions in older `--std` modes. Enable `-Wpedantic` to diagnose those
pre-standard uses, or `-Werror=pedantic` to reject them.

| Feature | Status | Notes |
|---|---|---|
| `//` single-line comments | ✓ | |
| `long long int` and `unsigned long long int` | ✓ | |
| `_Bool` | ✓ | |
| `_Float16` | ✓ | Half precision: the `f16` literal suffix, conversions, arithmetic that rounds after every operation, comparisons, truth tests, parameters and results, initializers, `FLT16_*`/`__FLT16_*`, and a native build parity. [^n3] |
| `_Complex` | ✓ | Native scalar representation with arithmetic, casts, assignment, and equality; unary `~z` is the GNU conjugate (`double _Complex w = ~z;` is `conj(z)`) |
| `_Imaginary` | ~ | Accepted as compatibility spelling for the corresponding complex type |
| Mixed declarations and statements | ✓ | |
| Variable declaration in `for` initialiser | ✓ | |
| Variable-length arrays (VLA) | ✓ | Allocated via VM heap (block scope only; one at file scope, a `static` one, a struct member and a compound literal of one are compile errors). [^n4] |
| Flexible array members (`struct { int n; int arr[]; }`) | ✓ | A non-empty brace initializer needs static storage (a global or `static` local), as in GCC and clang; `struct S s = {1, {2, 3}};` on an automatic object is an error. As in GCC, several designators may fill it (`{.a[1] = 1, .a[3] = 2}`). [^n5] |
| Designated initialisers — structs and arrays | ✓ | A designator into a whole struct value (`{[0] = s, [0].x = 1}`) keeps the other members of `s`; into a whole union value it keeps the bytes. gcc and clang differ here |
| Compound literals | ✓ | Postfix tails bind directly to the literal — `(struct P){30, 12}.x`, `(int[]){1,2,3}[0]`, and `((struct T *){p})->m` all parse (C99 6.5.2p5); `&` of a member through a literal serializes with the & bound inside the literal's initializer chain | |
| `inline` functions | ✓ | Unreferenced `static inline` functions are dropped; calls to the rest are ordinary calls. [^n6] |
| `restrict` pointers | ✓ | Parsed and stored on `Type`. The VM has no optimiser, so the non-aliasing property drives no codegen exploitation (the register deref cache and restrict memcpy-loop lowering were removed with the optimiser). [^n7] |
| Type qualifiers in array-parameter indices (`void f(int a[const static 10])`) | ✓ | `static` enforces minimum-size, emitting `-Wstatic-array-size` when a constant-size argument is too small (best-effort: bare pointer args not checked). [^n8] |
| `__func__` predefined identifier | ✓ | |
| Variadic macros `__VA_ARGS__` | ✓ | |
| `_Pragma(...)` operator | ✓ | |
| Hexadecimal floating-point literals (`0x1.8p+1`) | ✓ | |
| `u8"..."` UTF-8 string literals | ✓ | Elements are `unsigned char`, or `char` before C23. Invalid UTF-8 is an error here and in `u`/`U`/`L` literals; plain `'...'` and `"..."` keep the bytes |
| `u"..."` UTF-16 string literals | ✓ | |
| `U"..."` UTF-32 string literals | ✓ | |
| `u'...'` and `U'...'` character literals | ✓ | |
| Universal character names `\uXXXX` / `\UXXXXXXXX` | ✓ | |
| Trailing comma in enumerator list | ✓ | |
| Integer constant expressions — stricter rules | ✓ | |

---

## C11

| Feature | Status | Notes |
|---|---|---|
| `_Generic` type-generic expressions | ✓ | A controlling expression of enumerated type matches an association naming its implementation-defined underlying integer type, and vice versa (`_Generic((enum G){0}, unsigned int: …)` for an all-non-negative `enum G` whose enumerators fit `int`), matching GCC/clang; two separately declared enums stay mutually incompatible. [^n9] |
| `_Alignof` | ✓ | |
| `_Alignas` | ✓ | Can request more or less alignment than a declaration's own type, but never less than the type's own alignment — a request below that is a C17 6.7.5p4 constraint violation and a compile error, matching GCC/clang. Not allowed on parameters, typedefs, functions, `register` variables and bit-fields |
| `_Static_assert` (and `static_assert` via `<assert.h>`) | ✓ | At file, block and struct/union member scope; a member assertion adds no member. The message is optional (a `-Wpedantic` warning before C23) |
| `_Noreturn` | ✓ | Accepted via keyword, `__attribute__((noreturn))`, and `[[noreturn]]`; emits BTRAP after calls; warns on returns |
| `_Thread_local` | ✓ | TLS segment; each thread receives a private copy from the template |
| `_Atomic` types | ✓ | Plain reads and writes are atomic too, also of structs: the VM never switches threads inside an access, and a native build keeps the qualifier. [Layout](types.md#_atomic-layout) follows the system compiler. [^n10] |
| Anonymous structs and unions | ✓ | With `-fms-extensions`, a tagged or typedef-name struct or union with no member name is also a member; without it the declaration adds nothing and warns ([types.md](types.md#unnamed-struct-members)) |
| `char16_t` / `char32_t` types | ✓ | Provided by `<uchar.h>` |
| `u8`, `u`, `U` string and character literal prefixes | ✓ | See C99 row; support predates formal C11 adoption |

---

## C17 / C18

C17 is a bug-fix release — no new language features were added. All C11
language coverage figures apply.

---

## C23

| Feature | Status | Notes |
|---|---|---|
| `typeof` / `typeof_unqual` | ✓ | |
| `constexpr` for objects | ✓ | Object definitions require constant initializers that the type holds exactly, and may be used in constant-expression contexts: `constexpr float f = 0.1;` needs `0.1f` or a cast. A pointer has to be null. constexpr functions are not supported |
| `thread_local` storage-class spelling | ✓ | C23 keyword; allocates in the TLS segment |
| `alignas` / `alignof` | ✓ | C23 keywords for `_Alignas` / `_Alignof`; ordinary identifiers below C23 |
| Compound literal storage classes | ✓ | C23 `(static T){...}`, `(constexpr T){...}`, `(register T){...}`, and TLS spellings are parsed; static/constexpr/TLS literals use anonymous static storage, while register keeps automatic storage |
| `auto` type inference | ✓ | Deduces type as `typeof_unqual(initializer)` with array-to-pointer and function-to-pointer decay; initializer required; `const`, `volatile` and `constexpr` on the declaration stay on the variable; declarator attributes (`unused`, `aligned`, `cleanup`, …) apply to the variable. A bit-field gives no type and is an error, for `__auto_type` too. [^n11] |
| `nullptr` keyword / `nullptr_t` | ✓ | `nullptr_t` is defined in `<stddef.h>` via `typeof(nullptr)`. Serializes under a native build/`--emit=expanded`/`--emit=lowered`: cast destinations spell `(void *)`, since casting *to* `nullptr_t` is not valid C23 syntax; declarations keep the typedef name |
| `_BitInt(N)` arbitrary-precision integers | ~ | `N` in `[1,65535]` (`BITINT_MAXWIDTH`). The VM runs `N<=128`: `N<=64` uses scalar-register storage with mask/shift truncation; `N` in `(64,128]` uses address-based storage with runtime helpers on the host's `__int128`. A wider `N` parses and lowers under a native build/`--emit=expanded`/`--emit=lowered`, and the VM refuses it with an error naming a native build. [^n12] |
| Binary integer literals `0b10101010` | ✓ | |
| Digit separators `1'000'000` | ✓ | |
| `[[...]]` attributes | ~ | Parsed; see [attributes.md](attributes.md) for per-attribute status |
| `bool`, `true`, `false` as keywords (not just macros) | ✓ | Real keywords in `--std=c23`/`gnu23`; downgraded to ordinary identifiers below C23. `<stdbool.h>` still works (its macros are gated to pre-C23) |
| `u8` character literals (`u8'x'`) | ✓ | |
| Unnamed function parameters (`void f(int, double)`) | ✓ | |
| `static_assert` without message | ✓ | C23 one-argument form |
| `va_start(ap)` without `last`; `int f(...)` | ✓ | One-argument `va_start` in `--std=c23`/`gnu23`; earlier standards keep the two-argument form. Arguments after `last` are ignored. |
| Improved `enum` — underlying type, forward declaration, wide values | ✓ | `enum E : unsigned char { … }` sets size/align/signedness, and an enumerator it can't hold is an error; `enum E : bool` converts as `bool` does; `enum E : int;` forward-declares; values stored as `int64_t` (C23 §6.7.2.2). A definition after `enum E : int;` must repeat the `: int`. [^n13] |
| Compatible tag redeclarations | ✓ | C23 same-scope compatible `struct`, `union`, and `enum` redeclarations are accepted; incompatible redeclarations are diagnosed |
| Decimal floating-point (`_Decimal32`, etc.) | ~ | Parsed, type-checked and lowered as written under a native build/`--emit=expanded`/`--emit=lowered` (gcc accepts the GNU decimal extension, clang gets a guarded `#error`); declarations, `sizeof` and struct layout work everywhere. The VM refuses a decimal value with an error naming a native build, and nothing is folded. [^n14] |
| `char8_t` | ✓ | Defined in `<uchar.h>`; `u8'x'` literals have type `unsigned char` and value `char8_t`; `mbrtoc8`/`c8rtomb` implement the full §7.31.1 incremental UTF-8 state machine |
| Labels before declarations (at block scope) | ✓ | `case`, `default`, and goto-labels may directly precede object declarations inside a block, not as the body of an `if`, `switch` or loop; pre-C23 bare declaration after label is a hard error |
| Empty parameter lists `()` — C23 prototype semantics | ✓ | Pre-C23: `()` is an unprototyped (K&R) declaration accepting any arguments, passed after the default promotions (floating arguments travel as in a prototyped call), and a later prototype for the same function supplies the parameter types for the calls that follow it; in C23, `()` is equivalent to `(void)`. Use `-Wstrict-prototypes` to warn about non-prototype `()` in pre-C23 modes |
| `exp10`, `sinpi`/`cospi`/`tanpi`, `asinpi`/`acospi`/`atanpi`/`atan2pi`, `exp2m1`/`exp10m1`/`log2p1`/`log10p1`/`logp1`/`rsqrt`/`powr`/`pown`/`rootn`/`compoundn` (`<math.h>`) | ✓ | `double`/`float`/`long double` variants implemented (native on macOS/glibc where available, portable shims otherwise, with exact integer/half-integer special-casing for `sinpi`/`cospi`/`tanpi`) |

### Preprocessor

| Feature | Status | Notes |
|---|---|---|
| `#elifdef` / `#elifndef` | ✓ | |
| `#warning` | ✓ | |
| `#embed` | ✓ | Supports `limit()`, `prefix()`, `suffix()`, `if_empty()`, `__has_embed()`; the filename may also be a URL (`#embed <https://...>`) in curl-enabled builds (optional, `CCCC_HAS_CURL=1`), fetched into the same cache URL `#include` uses. [^n15] |
| `__VA_OPT__` | ✓ | |
| `__has_c_attribute` | ✓ | Returns C23 version date (`202311L`) for standard C23 attributes; `1` for CCCC vendor attributes |
| `__has_include` | ✓ | Checks CCCC, `-I`, and `-i` include paths; also accepts URLs in curl-enabled builds, probing the same shared cache a real fetch uses (non-curl builds report 0 for URLs) |
| `__has_include_next` | ✓ | Searches from the directory after the one the current file was found in, like `#include_next`, continuing through framework directories |
| `__has_declspec_attribute` | ✓ | Recognized and parses correctly; always returns `0` (CCCC supports no `__declspec` attributes) |
| `__has_warning` | ✓ | Recognized and parses correctly; always returns `0` (no `-W`-name-keyed diagnostic registry) |
| Unrecognized `__has_*`-shaped operator | ✓ | Evaluates to `0` and warns (`-Wcpp`) naming the operator, whether literal or reached through a macro expansion, instead of a "not a function" error |
| Leading `#!` (shebang) line | ✓ | CCCC-specific: a `#!` on line 1 of the command-line input file (or a file piped via `-`) is blanked before tokenization, so line numbers are unaffected. Not applied to `#include`d files, which still error on a stray `#!`. |

---

## GNU Extensions

| Feature | Status | Notes |
|---|---|---|
| Predefined target macros (`__INT*_MAX__`, `__*_TYPE__`, `__*_FMT*__`, `__FLT_*__`/`__DBL_*__`/`__LDBL_*__`, `__BYTE_ORDER__`, `_LP64`, Apple `__MACH__`/`__APPLE_CC__`) | ✓ | Values follow CCCC's type model; clang identity and feature macros (`__clang__`, `__BLOCKS__`, `__ARM_*`, `__GCC_ATOMIC_*`, `__INT_LEAST*`/`__INT_FAST*`) are not defined. See [headers.md](headers.md) |
| Statement expressions `({ ... })` | ✓ | |
| 128-bit integers `__int128` / `__int128_t` / `__uint128_t` | ✓ | Runs on the VM's `_BitInt(128)` helpers, which compute on the host's `__int128`. [^n16] |
| `__attribute__((...))` | ~ | Parsed; `aligned`, `packed`, `unused`, `deprecated`, `format`, `nodiscard`, `warn_unused_result`, `fallthrough`, `noreturn`, `error`, `warning`, `constructor`, `destructor`, `sentinel`, `alloc_size`, `malloc` supported; unknown names are errors (see [attributes.md](attributes.md)) |
| Labels as values `&&label` | ✓ | |
| Computed goto `goto *expr` | ✓ | |
| Switch case ranges `case 1 ... 5:` | ✓ | A range overlapping another case label (range or scalar) is a compile error, same as a duplicate scalar case value |
| Range designators `[first ... last] = value` | ✓ | The value is evaluated once. A value with its braces elided fills every element: `int a[4][2] = {[0 ... 2] = 1, 2};` gives `{1,2} {1,2} {1,2} {0,0}`, where GCC gives `{1,0} {1,0} {1,2} {0,0}` |
| Zero-length arrays `int arr[0]` | ✓ | A negative length, or an array over 2 GiB, is an error |
| Empty structs and unions | ✓ | GNU extension; empty aggregates have size 0 |
| Nested functions | ✓ | Access to parent-scope variables via static link. `auto int g(int);` declares one ahead of its definition, as in GCC. Direct calls and `cleanup(fn)` only: using one as a pointer (`qsort(a, n, 4, cmp)`), or calling it from a block outside which it is defined, is a compile error. Serializes under a native build/`--emit=expanded`/`--emit=lowered` too — see [Serialized-output divergences](native-differences.md#behaviour-differences) for the lowering shape and its residual gaps |
| Blocks `^{ ... }` (Clang/Apple) | ✓ | Capture-by-value plus `__block` by-reference; nest to arbitrary depth (transitive capture through enclosing descriptors); `Block_copy` heap-duplicates the descriptor so a block can escape its frame, `Block_release` frees that copy. A block literal can be variadic (`^(int n, ...)`, with at least one named parameter) and reads its tail through `<stdarg.h>`. A block can be a function's result (`int (^make(int k))(int)`), an array element (`int (^table[3])(int)`) or the result of a function pointer. [^n17] |
| `__builtin_*` | ✓ | Lowered by the compiler; see [Built-in Functions](stdlib.md#built-in-functions) |
| `__atomic_*` builtins | ✓ | Any type, in the `_n` and generic forms; fetch-and-op on integers, pointers and, for add and sub, floating types; sequentially consistent in the VM, memory orders and single-instruction fetch-and-op honoured by a native build; see [Atomic Operations](stdlib.md#atomic-operations) |
| `__thread` storage class | ✓ | TLS segment; per-thread private storage. Accepted under every `--std` |
| `__restrict` / `__restrict__` | ✓ | Spelling aliases for `restrict` (see `restrict` entry above). Accepted under every `--std`, including `c89` |
| `__inline` / `__inline__` | ✓ | Spelling aliases for `inline`; recognized as GCC keyword aliases (GCC compatibility). Accepted under every `--std`, including `c89`; plain `inline` is accepted under `gnu89` and rejected only under strict `c89` |
| `__typeof__`, `__typeof` | ✓ | Keyword spellings of `typeof`, kept as written in `--emit=preprocessed` output |
| `__auto_type` | ✓ | GNU type inference in every `--std`; same rules as C23 `auto` (see [types.md](types.md#inferred-declarations)) |
| `asm(...)`/`__asm__(...)`/`__asm(...)` inline assembly | ✓ | `asm(...)` statements are no-ops by default; `-fasm-passthru` compiles via native CC and executes via FFI; custom callback via `cc_set_asm_callback`. [^n18] |
| File-scope `asm("...");` (basic asm outside a function) | ✓ | One string literal. The VM skips it (`-Wignored-features`); `-fasm-passthru` assembles it into the host library; a native build/`--emit=expanded` emit `__asm__("...");` verbatim and `--emit=lowered` omits it. See [inline-asm.md](inline-asm.md#file-scope-asm) |
| GNU extended asm (`asm [volatile\|inline\|goto] ("tpl" : outputs : inputs : clobbers : labels)`) | ✓ | The full grammar parses, including `[name]` symbolic operands, constraint strings, clobbers and `asm goto` labels (resolved like ordinary `goto` labels, including inside `Quote()` templates). [^n19] |
| GNU `asm("symbol")` declaration labels | ~ | Supported on function declarations, including typedef-based and multi-declarator declarations; the label is used as the external FFI symbol name |
| `__attribute__((vector_size(N)))` generic vectors | ~ | The VM has their layout, copies and elements; operators need a native build ([vectors.md](vectors.md)) |
| clang `ext_vector_type(N)`, `neon_vector_type(N)`, `neon_polyvector_type(N)` | ✗ | An error; use `vector_size` |

---

## Microsoft Extensions

A subset of MSVC's compiler extensions is recognised by CCCC. The feasibility,
no-op policy, and the question of which extensions to support versus reject
are open design questions.

| Feature | Status | Notes |
|---|---|---|
| `__declspec(align(n))` | ✗ | Spelling alias of `__attribute__((aligned(n)))` — pending |
| `__declspec(deprecated)` | ✗ | Maps to existing `-Wdeprecated` — pending |
| `__declspec(dllimport)` / `dllexport` | ✗ | CCCC module export — pending |
| `__declspec(naked)` | ✗ | No-op in the VM — pending |
| `__declspec(noalias)` / `noinline` / `inline` | ✗ | Hint-only — pending |
| `__declspec(noreturn)` / `nothrow` | ✗ | C11 equivalents exist — pending |
| `__declspec(restrict)` | ✗ | Not yet implemented (the `restrict` qualifier is supported, not this MSVC spelling) |
| `__declspec(safebuffers)` / `selectany` / `code_seg` / `allocate` | ✗ | No-op shims — pending |
| `__declspec(thread)` | ✗ | TLS via VM per-thread storage — pending |
| `__cdecl` / `__stdcall` / `__fastcall` / `__thiscall` / `__vectorcall` | ✗ | Calling-convention keywords, no-op (CCCC has a single VM ABI) — pending |
| `__ptr32` / `__ptr64` / `__sptr` / `__uptr` / `__unaligned` / `__w64` | ✗ | Pointer modifiers, no-op — pending |
| `__forceinline` | ~ | Folds to `inline` — pending `__declspec` alias |
| `__assume(expr)` | ✗ | Optimizer hint — pending |
| `__noop` | ✗ | Variable-arg no-op builtin — pending |
| `__debugbreak` | ✗ | Trap opcode — pending |
| `__int8` / `__int16` / `__int32` / `__int64` | ✗ | Spelling aliases of `<stdint.h>` types — pending |
| `__try` / `__except` / `__finally` / `__leave` | ✗ | SEH; parsing is non-trivial and tied to the Windows kernel unwinder |
| `__declspec(uuid)` / `__uuidof` | ✗ | COM-specific; not applicable to C |
| `__clrcall` / `__interface` / `__if_exists` / `#pragma managed` | ✗ | C++/CLI-specific; rejected |
| `__readfsbyte` / `__readgsbyte` / `__readcr*` | ✗ | Segment-prefix intrinsics — pending |
| `_ReturnAddress` / `_AddressOfReturnAddress` | ✗ | VM frame inspection opcode — pending |
| `_InterlockedCompareExchange*` / `_InterlockedExchange*` / `_InterlockedIncrement*` / `_InterlockedAdd*` | ✗ | Layered on existing `__atomic_*` opcodes — pending |
| `_rotl8/16/32/64` / `_rotr8/16/32/64` | ✗ | Rotate intrinsics — pending |
| `_bittest*` / `_bittestandset` / `_bittestandreset` / `_bittestandcomplement` | ✗ | Bit-test intrinsics — pending |
| `__popcnt16/32/64` | ✗ | Population count intrinsics — pending |
| `__cpuid` / `__cpuidex` | ✗ | Host CPU info — pending |
| `__emul` / `__emulu` / `_umul128` / `__umulh` | ✗ | 64-bit multiplication helpers — pending |
| `#pragma once` | ✓ | |
| `#pragma comment(lib, "x")` | ✗ | Written in guest source it is silently ignored (`handle_pragma_body`, `src/core/preprocess.c`, has no `comment` branch) — it does not queue a library the way `#pragma cccc link("x")` does. [^n21] |
| `#pragma warning(push/pop/disable/default)` / `suppress:` | ✗ | Maps to CCCC's `-W` system — pending |
| `#pragma pack(N)` / `pack()` / `pack(push[, ident][, N])` / `pack(pop[, ident])` | ✓ | Caps (rather than forces, like `packed` does) a subsequent struct/union's implicit member alignment at `N` (a power of two, 1–16) — an explicit member `aligned(N)`/`_Alignas(N)` request is capped too, unlike `__attribute__((packed))`, which an explicit request always overrides (verified directly against gcc-16/clang). [^n22] |
| `#pragma message("...")` | ✓ | |
| `#pragma region` / `#pragma endregion` | ✗ | IDE-only, no-op — pending |
| `#pragma intrinsic(...)` / `#pragma function(...)` | ✗ | Intrinsic toggle, no-op — pending |
| `#pragma optimize(...)` | ✗ | No-op — the VM has no optimiser |
| `#pragma loop(...)` | ✗ | Loop-hint pragma, no-op — pending |
| `#pragma data_seg` / `bss_seg` / `code_seg` | ✗ | Section placement, no-op — pending |
| `#pragma section(...)` | ✗ | No-op — pending |
| `#pragma init_seg("lib")` | ✗ | No-op — pending |
| `#pragma runtime_checks(...)` / `strict_gs_check` | ✗ | No-op — pending |
| `__pragma(...)` | ✗ | In-macro pragma wrapper — pending |
| `_MSC_VER` / `_MSC_FULL_VER` / `_MSC_BUILD` | ✗ | CCCC-specific value in compat header — pending |
| `_MSVC_LANG` / `_MSC_EXTENSIONS` | ✗ | `201710L` / `1` in compat header — pending |
| `_MSC_WARNING_DURATION` | ✗ | `0` in compat header — pending |
| `__FUNCSIG__` / `__FUNCDNAME__` / `__FUNCTION__` | ✗ | Implementable via reflection — pending |
| `__COUNTER__` | ✗ | Pre-existing extension? verify and document — pending |

---

## Attributes

Attribute support (`__attribute__((...))` and `[[...]]`) has its own reference: [attributes.md](attributes.md).

## Limits

Nested expressions, statements, blocks, declarators, initializers and `#if` expressions can be tens of thousands of levels deep; the limit is the compiler's 256 MB stack, or 100,000 levels in a function body. Deeper input is an error, `nesting too deep`.

## See also

- [native.md](native.md) — a native build/`--emit=expanded`/`--emit=lowered` serializer scope:
  the admissibility rule, GNU-extension and C23-lowering coverage, refused
  constructs, and the documented VM/serialized-output divergences.
- [stdlib.md](stdlib.md) — standard library (C23 headers) and
  `__builtin_*` coverage.

[^n1]: A bare array name used as a value (not under `&`) still decays to an element pointer as usual; only `&a`'s own static type changed
[^n2]: Outside `packed` and `#pragma pack`, a struct's own overall size/alignment additionally rounds up to cover each bitfield member's full declared-type storage unit, matching GCC and clang (`int f : 5;` reserves a whole 4-byte `int` slot, not just 5 bits). **Unnamed** bit-fields follow the platform ABI, because the compilers differ there: on Linux aarch64 (AAPCS64) they contribute alignment, and on macOS arm64 and x86_64 they contribute nothing, as with clang (gcc on macOS arm64 follows AAPCS64 and gives a different layout). Where they contribute, a **nonzero-width unnamed** bit-field (`int : 3;`) acts like a named one — suppressed by `__attribute__((packed))` and capped by `#pragma pack(N)` the same way. A **width-0** unnamed bit-field (`int : 0;`) is a different rule, not a special case of the above: it contributes its declared type's alignment *unconditionally*, surviving both `packed` and `#pragma pack(N)`. A bit-field's own explicit `__attribute__((aligned(N)))` — the GNU spelling only, `_Alignas(N)`/`alignas(N)` is rejected on a bit-field with a diagnostic matching GCC's ("alignment specified for bit-field"), and a C23 `[[...]]` attribute after the width is a CCCC extension that gcc and clang reject — aligns its storage unit and always raises the struct's own alignment, surviving `packed` and capped by `#pragma pack(N)` the same way an ordinary member's explicit alignment is, even on an *unnamed* bit-field, but only where unnamed bit-fields contribute (Linux aarch64); on macOS arm64 `struct { char c; int : 5 __attribute__((aligned(8))); char d; }` is size 10, alignment 1, as with clang. A `packed` struct otherwise keeps the fully compact layout for everything except the width-0 case above
[^n3]: A value is its 16-bit pattern; arithmetic runs in `float` and the result is rounded back to `_Float16`, as on a host with native half arithmetic (Apple clang). A `_Float16` converts to and from other types through `double`. Remainder, bitwise, shift and `~` operators are errors, as for any floating type, and a `_Float16` cannot be passed through `...` (convert it to `double`). Registered host functions take and return it as a `float` carrying the 16 bits; a native build calls into a host that lacks them are not supported.
[^n4]: A VLA of any dimension — including a multi-dimensional VLA (`int v[n][m]; v[1][2]=...;`) — round-trips through `--emit=expanded`/a native build as a real C VLA. `&v` has the standard (non-decayed) type `int (*)[n]` — like a fixed-size array's `&a`, it does *not* decay to a pointer to the element type, so `&v + 1` strides a whole row, not one element — and yields the array's real data address; a whole-row assignment to a VLA lvalue (`v[1] = w[2];` where each side is itself a row of a multi-dimensional VLA) is a compile error, "not an lvalue", the same as for a fixed-size array. Pointer-to-VLA-row subtraction (`&v[1] - &v[0]` on a 2-D VLA, both sides `int (*)[m]`) divides by the row's runtime byte size, giving the correct element count in both directions. **Brace initialization is a deliberate CCCC extension** — real GCC/clang reject `int v[n] = {...}` outright ("variable-sized object may not be initialized") — supported for any dimension, including a multi-dimensional VLA (`int v[n][m] = {{1,2},{3,4}}`); a short row or short outer initializer zero-fills the remainder, the same as a fixed-size array's partial initializer — an explicit zero-fill (`ND_MEMZERO`, the runtime `vla_size` byte count) now runs ahead of the initializer, matching every other partial-initializer path; a fresh alloca'd block happening to already read as zero is not relied on, so this holds under `--safety=poison`/`-2`/`-3` too. Excess initializers (`int u[k] = {1,2,3}` with `k == 1`) are not statically diagnosable in principle — if the length were an integer constant expression it would not be a VLA — but are caught by the same generic runtime bounds machinery as any other overrun, at `-2`/`-3`; silent at default/`-1`, consistent with every other out-of-bounds write at those levels. This is the one deliberate carve-out from `-Wexcess-init`, which diagnoses the identical excess-element shape for every *statically* checkable target — a fixed-size array or a struct. Real GCC/clang reject the VLA construct outright and the extension therefore remains CCCC-only, but with both concrete correctness objections resolved it is kept rather than removed. A VLA local (or a pointer-to-VLA local) can be used by a nested function or a block, with any number of runtime sizes
[^n5]: `sizeof`, `typeof` and struct copies of the object use the declared struct (tail counts as 0, and is not copied), not the initializer's length
[^n6]: The VM has no inliner. A GNU `extern inline` definition (`gnu_inline`, or any `extern inline` under `--std=gnu89`/`c89`) is inline-only: it is compiled only when called, and a later non-inline definition in the same file, or a real definition in another file, takes precedence
[^n7]: Under a native build the qualifier is serialized verbatim and the host cc acts on it
[^n8]: `const`/`volatile`/`restrict` inside `[...]` are applied to the decayed pointer (e.g. `[const N]` → `int *const`); VLA-form qualifiers (`[const n]`) not yet adjusted.
[^n9]: `_Bool` and tagged `struct`/`union` associations match. Inside an association a bare `enum Tag` reference may not restate a C23 `enum E : T` underlying type — the `:` there is the association colon — and doing so is a compile error; a braced `enum Tag : T { … }` *definition* in that position is still accepted (matching GCC; clang rejects any type definition in an association). A selection with two `default` associations, or two associations that specify compatible types (C23 6.7.11p2), is a compile error — except that `long` vs `long long` arms are accepted (CCCC models them as one type) and `char *` vs `const char *` arms, and `_Atomic int` vs `int` arms, are not treated as compatible. Arm *selection* honors pointee qualifiers too, so a `char *` / `const char *` pair resolves by the controlling type rather than by listing order (the `<string.h>` const-correct dispatch macros no longer depend on arm order); a top-level qualifier on an association (`const int:`, `_Atomic int:`) can never be selected by an unqualified controlling expression, since lvalue conversion strips the controlling expression's own `const`/`volatile`/`restrict`/`_Atomic` first (matching GCC/clang).
[^n10]: `<stdatomic.h>` macros (`atomic_load/store/exchange/compare_exchange`) emit ALDR/ASTR/AXCHG/ACAS opcodes with mixed-access detection under `-fthread-safety`; `atomic_fetch_add/sub/or/xor/and` run as a CAS retry loop over the same opcodes in the VM and as the single host `__atomic_fetch_*` builtin under a native build for 1/2/4/8-byte integers and pointer add/sub — genuinely atomic on both, no GIL dependency; the `_explicit` forms pass a constant order and the `weak` flag to a native build. `_Atomic x op= y` and `x++` emit the same builtin for `+ - & | ^`. `atomic_thread_fence`/`atomic_signal_fence` lower to a real `__atomic_thread_fence`/`__atomic_signal_fence` under a native build (a new `ND_FENCE` node); under the VM they order nothing further, since the GIL already makes every guest memory access sequentially ordered
[^n11]: A pointer declarator (`auto *p = &x`) and several declarators per declaration are accepted; `-Wauto-declarator` flags them, since gcc rejects them (see [types.md](types.md#inferred-declarations))
[^n12]: `wb`/`uwb` literal suffixes infer their full-precision width directly from the literal's digit text. A file-scope/`static` initializer for a `_BitInt(N)` global with `N<=128` (any constant arithmetic, not just a bare literal) folds at compile time via the same helpers the VM runs, so the value matches what a local of the same type would compute at runtime. For `N>128` only a constant that fits in 128 bits (a literal, a widening cast of one, a negated literal) is a static initializer, and an integer constant expression (array size, `case`, `static_assert`) that needs a wider value is an error. A bit-field whose declared type is a wide `_BitInt` is accessed byte-granularly, since the enclosing struct is laid out compactly and need not contain the full `sizeof(T)` bytes; past 128 bits the enclosing struct is emitted as opaque bytes, see [Wide `_BitInt` bit-fields](native-differences.md#wide-_bitint-bit-fields). `_Alignof` for a `_BitInt(N)` container: `N<=64` follows the container's own natural size/alignment (1/2/4/8); `N` in `(64,128]` is 16 (the `__int128` host container a native build/`--emit=expanded` lowers it to, see [Serialized-output divergences](native-differences.md#behaviour-differences)); `N>128` stays at 8. `N>128` lowers to an emitted multi-word container and runtime, see [Serialized-output divergences](native-differences.md#behaviour-differences).
[^n13]: A plain enum with no `: type` of its own also *selects* its underlying type from the enumerator values actually seen, matching gcc-16/clang exactly (an extension predating C23 §6.7.2.2's "must represent every enumerator" requirement): any negative enumerator plus one past `INT32_MAX`/before `INT32_MIN` widens to `long long` (8/8, signed); an all-non-negative enum stays 4 bytes and becomes `unsigned int`, or widens to `unsigned long` (8/8) past `UINT32_MAX`. C17/C23 §6.7.2.2p3 still gives each *enumerator identifier* type `int` (not the enum's own compatible type) whenever the enum has no fixed `: type` base and every value fits `int` — `enum G { G1 = 1 }; sizeof(enum G) == 4` and `(enum G)-1 < 0` is false (unsigned), but `sizeof(G1) == 4` and `-1 < G1` is true (`G1` itself is a plain `int`) — verified against gcc-16/clang, `-std=c17` and default C23 alike. Inside the body an enumerator is `int` when its value fits, otherwise the type of its initializer (`A = 0xffffffffu` is `unsigned int`); one without an initializer takes the previous enumerator's type, widened (to `long`, or `unsigned long` for an unsigned one) when the value no longer fits. Enumerators are limited to 64 bits (#713), and an enum with both a negative enumerator and one past `INT64_MAX` is an error. A `packed` enum instead takes the smallest of 1, 2, 4 or 8 bytes that holds every value, unsigned unless one is negative.
[^n14]: `df`/`dd`/`dl` literal suffixes, `+ - * /`, unary `-`, comparisons and conversions type-check and print as written in lowered output. No decimal value is computed by cccc: a decimal initializer is not folded (a global's is printed as its expression, and a decimal is not valid in an integer constant expression), `printf`/`scanf` have no `%Hf`/`%Df`/`%DDf`, and `<decimal_math.h>`, `strtod32/64/128` and `DEC*` in `<float.h>` do not exist.
[^n15]: `__has_embed()` is URL-aware there too, probing through that same shared cache
[^n16]: `unsigned __int128` is honoured; `__SIZEOF_INT128__` is defined so feature-detecting code selects these paths. `sizeof` is 16 and `_Alignof` is 16, matching clang/gcc on every supported target (x86_64 and aarch64, Linux and macOS). A file-scope/`static` `__int128` initializer (constant arithmetic, not just a bare literal) folds at compile time the same way as any other `_BitInt(N<=128)`. Serializes under a native build/`--emit=expanded`/`--emit=lowered` as the real host `__int128`/`unsigned __int128`; see [Serialized-output divergences](native-differences.md#behaviour-differences) for `_BitInt(N)` widths beyond 128 bits.
[^n17]: Serializes under a native build/`--emit=expanded`/`--emit=lowered` too — see [Serialized-output divergences](native-differences.md#behaviour-differences) for the lowering shape and its residual gaps
[^n18]: All three alternate-keyword spellings are accepted in statement position, matching `is_asm_label_tok`'s existing acceptance of all three for `asm("symbol")` declarator labels. **a native build/`--emit=expanded`/`--emit=lowered` always emit `__asm__(...)` verbatim** (never bare `asm`, which GCC/clang both disable as a keyword under a strict ISO `-std=cNN` — confirmed on real GCC and on the `cccc-linux-amd64` container's clang, which reproduce the failure Apple clang's leniency does not), regardless of `-fasm-passthru` — the one construct where serialized output deliberately does not mirror default VM behaviour, since there is no way to evaluate host assembly inside the VM at all. Executing it is the host compiler's job, and `-fasm-passthru` governs VM execution only. See [Serialized-output divergences](native-differences.md#behaviour-differences) and the note there (dedicated asm suite, skipped natively)
[^n19]: Output constraints must start with `=` or `+`, outputs must be modifiable lvalues, operand names must be unique, at most 30 operands (`+` counts twice), and `%N`/`%[name]`/`%lN` references in the template must exist. A native build/`--emit=expanded`/`--emit=lowered` emit the statement verbatim, qualifiers included. The VM does not execute it: outputs keep their value and `asm goto` never jumps, reported by `-Wignored-features` for statements with outputs or labels. `-fasm-passthru` runs it on the host with operands passed by address (see [inline-asm.md](inline-asm.md)). A `cc_set_asm_callback` callback receives the template only, not the operands
[^n21]: Not emitted either: `--emit=preprocessed`/`--emit=expanded`/`--emit=lowered` output re-emits a queued `#pragma cccc link("x")` library as `#pragma cccc link("x")` itself (`src/core/serialize_program.c`/`src/core/tokenize.c`), not as `comment(lib, ...)`, so that output round-trips if fed back to cccc (resolved). A native build doesn't emit either spelling — the library reaches the host linker directly via `-l`
[^n22]: Parsed into a push/pop stack (`handle_pragma_pack`, `src/core/preprocess.c`, mirroring `#pragma GCC diagnostic push/pop`'s own mechanism) and stamped onto every token so `struct_decl`/`union_decl` (`src/core/parse_types.c`) can read the value in effect at each aggregate's definition, regardless of source order. Re-emitted for a native build/`--emit=expanded`/`--emit=lowered` as `#pragma pack(push, N)`/`pack(pop)` wrapped tightly around just the affected definition (`src/core/serialize_type.c`) — not the earlier verbatim, hoisted-to-the-top replay, which applied to the wrong structs entirely. A `#pragma pack` change *inside* a struct/union body (between two members) is rejected outright rather than silently mis-applied. An anonymous (tagless, no typedef) struct/union under an active pack gets a synthesized tag in a native build/`--emit=expanded` output so the pragma can wrap its definition; under `--emit=lowered`, or as a C11 anonymous member, it has no definition line to wrap and is rejected: give it a tag or typedef.
