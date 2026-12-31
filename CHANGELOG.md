# Changelog

All notable changes to CCCC are documented here. Format loosely follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Version history
before the 0.1.0 reset is not relisted here — see the ticket tracker and
`git log` for the historical record.

## [Unreleased]

### Removed

- **Breaking:** six `--safety=` detectors, their `#pragma cccc config` keys and their `CCCC_*` flags. Nothing that is a bug goes unreported:

  | Removed | Flag | Instead |
  |---|---|---|
  | `tagging` | `CCCC_MEMORY_TAGGING` | `uaf-keep`, `CCCC_UAF_KEEP` |
  | `provenance` | `CCCC_PROVENANCE_TRACK` | `arith` alone does the whole check |
  | `cfi` | `CCCC_CFI` | `stack-canaries` checks the return address too |
  | `random-canaries` | `CCCC_RANDOM_CANARIES` | None |
  | `stack`, `stack-errors` | `CCCC_STACK_INSTR`, `CCCC_STACK_INSTR_ERRORS` | None. A full stack is reported at every level |

### Changed

- **Breaking for hosts:** in a VM made with `cc_new`, guest code that calls `exit`, `quick_exit`, `_Exit` or `abort` ends the running call, not the process. `cc_call` returns `CC_CALL_EXITED` with the status in `ret`; `cc_set_exit_ends_process` turns it off. See [embedding.md](docs/embedding.md#guest-code-that-exits).
- **Breaking for hosts:** in a VM made with `cc_new`, a crash in guest code, or in a string or memory function it calls, is a fault that `cc_call` and `cc_run` return -1 for. The first of these calls, or the first compile that runs comptime code, installs handlers for `SIGSEGV`, `SIGBUS`, `SIGFPE` and `SIGILL`, which pass the host's own crashes on. See [embedding.md](docs/embedding.md#bad-pointers).
- **Breaking for hosts:** a VM made with `cc_new` prints no warnings, errors or fault reports. Read them with `cc_get_diagnostic` and `cc_fault_message`; `cc_print_all_errors` still prints the first two.
- `stack-canaries`, on from `-1`, also reports writes that jump over the guard word to the saved frame pointer or the return address. The first crashed the VM without a report, the second was found at `-3` only.
- `-3` no longer stops correct programs that recurse deeply.
- A use after free has one report, `USE-AFTER-FREE DETECTED`, at every level.
- `_Alignas` on a parameter, a typedef, a function or a `register` variable is an error, as in clang and gcc. It was accepted, and on a parameter it did nothing. `__attribute__((aligned(N)))` may still stand there.
- A nested function in a body quoted outside `WithFn(fn)` that uses variables of the body or of `fn` is an error. With parameters it read garbage, and native builds refused it.
- A `constexpr` initializer has to be exactly representable in the object's type, as C23 requires. `constexpr unsigned char c = 300;`, `constexpr float f = 0.1;`, `constexpr int i = 3.0;` and pointers that aren't null are errors.
- `auto` and `__auto_type` refuse a bit-field as the initializer. `s.b + 0` works.
- An enumerator that doesn't fit in the enum's underlying type is an error, as in `enum E : unsigned char { A = 300 };`. The value was cut off.
- A negative array length and an array over 2 GiB are errors. The length was treated as missing, or cut to 32 bits.
- A hex or octal escape that its character type cannot hold is an error, as in `"\x1ff"`. The value was cut off.
- A `u8"..."` literal is an array of `unsigned char`, as in C23, also when joined with a plain literal. With `--std=c17` and older it stays `char`.
- A constant that does not fit where it is used is an error: an enumerator of more than 64 bits, and a bit-field width, array designator or alignment outside the range of `int`. The low bits were used.
- An alignment that is not a power of two is an error in `_Alignas` and `aligned`, as in clang and gcc.
- `-Wlogical-op` warns only about a number other than 0 and 1 that is written as an operand of `&&` or `||`, as in `x && 4`. Macros, `true`, `sizeof` and enumerators are silent.
- A string literal is an array of `char` instead of `const char`, as in C: `auto p = "a"` is a `char *`. Writing to a literal directly is still an error. `__func__` is `const`.
- `<assert.h>` no longer includes `<stdio.h>` and `<stdlib.h>`. Code that uses `printf` or `abort` has to include them itself.
- A float converted to an integer type it does not fit becomes the nearest value of that type, and NaN becomes 0, in the VM, in native builds and in constants. C leaves this undefined. `(int)5e9` was 705032704 and `(unsigned char)-1.0` was 255; they are 2147483647 and 0. Conversions between vectors keep the host's result.
- `-3` stops a program at such a conversion, through the new detector `float-cast`. `--safety=-float-cast` turns it off.
- **Array builders:** `MakeArray` and `InitArray` refuse the element types that a written array refuses: functions, incomplete types, and types whose size is not a multiple of their alignment.
- **Address of a value in a macro:** `MakeUnary(NK_ADDR, x)` is an error when `x` is the result of a call, a member of one, a statement expression or a bit-field, as for a written `&x`. Some of these worked in the VM and gave C that no compiler accepts. `MakeAssign` refuses a target that cannot be assigned to.

### Added

- `cc_set_native_output`, `cc_write_native_c` and `cc_native_flag`: a host writes its program as C for another compiler. See [embedding.md](docs/embedding.md#native-code).
- A host's program can use comptime code, and headers made of it such as `<cccc/derive.h>`: link `libcccc_comptime.a` (`make comptime`) and call `cc_enable_comptime` before `cc_new`. `cc_comptime_allow` is the host's `--comptime-allow`. See [embedding.md](docs/embedding.md#comptime).
- A host can read what a program and its headers declare, with types, struct layouts and the values of constants and macros: `cc_get_declaration`, `cc_get_type` and `cc_get_member`. See [embedding.md](docs/embedding.md#declarations).
- `cc_interrupt` stops a running `cc_call` or `cc_run` from a signal handler or another thread, and a handler can let it go on. `cc_interrupt_on_signal` ties it to Ctrl-C. See [embedding.md](docs/embedding.md#interrupts).
- A host's program can use shared libraries: `cc_link_library`, or `#pragma cccc link` in its source, ties the functions and variables that the source declares to the library's. `cc_library_dir` and `cc_include_after` add places to look. See [embedding.md](docs/embedding.md#libraries).
- Programs built with cccc can have any license: an [exception](LICENSE-EXCEPTION.md) to the GPLv3 covers the parts of cccc inside them.
- A host program can read what went wrong: `cc_diagnostic_count` and `cc_get_diagnostic` give the message, file, line and column of each error and warning, `cc_fault_message` the report of a run-time fault. See [embedding.md](docs/embedding.md#errors).
- A host program can compile C without a `main` and call its functions with `cc_call`. `cc_run` returns -1 without one.
- `cc_compile_file` and `cc_compile_string` add to a VM that already holds a program. A later source sees the earlier ones and can define a function again; one with an error changes nothing. See [embedding.md](docs/embedding.md#adding-code).
- `make shared` (`./cccc build build.c core_lib_shared`) builds the core as a shared library that exports only what `cccc.h` declares.

### Fixed

- Quoted code and comptime functions can use a struct that names itself through a typedef, `typedef struct L L; struct L { L *next; int x; };`, and structs that name each other. `L` was an incomplete type.
- `make CC=gcc-16` builds cccc with the macOS 27 SDK.
- `--emit=lowered` declares the typedefs that generated code uses, such as `typedef unsigned Num;`, from the main file and from headers with cccc marks. They were left out, and the output did not compile.
- **Emit blocks in `--emit=lowered`:** the structs, typedefs and enums that a block uses from outside it are printed before the block. They were left out, so the output did not compile on its own.
- **Calls in a `return`:** the VM no longer gives `return f(&(V){40, 2});` a pointer to memory that the call overwrites. The same goes for an address from a statement expression, kept in an integer or stored atomically.
- `static __int128 x = 1e30;` has the right value. Without a cast the value was cut to 64 bits, as it was for a `_BitInt` of more than 128 bits.
- Converting a `_Float16` or `_Complex` value to `__int128` works under `cccc run`. It gave a stray value or crashed.
- `__builtin_va_list`, `__builtin_va_start`, `__builtin_va_arg`, `__builtin_va_copy` and `__builtin_va_end` work without `<stdarg.h>`, and in quoted code. A list that is not a `va_list` is a clear error.
- Including `<assert.h>` again after defining or undefining `NDEBUG` switches `assert` off or on.
- A failed `assert` prints the file, line, function and expression to stderr, as in `a.c:2: main: Assertion 'x == 1' failed.` It printed only the expression, to stdout.
- `L"a"` and `L'a'` have the type of `wchar_t` on Linux arm64, where it is unsigned.
- `--safety=types` no longer reports reading one member of a union through a pointer after writing another through a pointer.
- `-Wignored-features` no longer says that `_Atomic` is not atomic. Every access is atomic, in the VM and in native builds.
- `-Wformat` read the bytes of a global `char *` as the format string. It checks string literals and `const` arrays.
- `-Wconversion` no longer warns about a comparison, `!x`, `x && y`, or a `?:` between values that fit.
- A native build gives a variable of an unnamed enum the size and sign of the enum. It was always an `int`.
- `_Static_assert` and `__builtin_choose_expr` read a condition of more than 64 bits whole. `(__int128)1 << 64` was false.
- An enumerator above `LLONG_MAX` is an `unsigned long`: `enum { A = 18446744073709551615ull };` made `A` -1. Comparing an enum of 64 bits with an `int` no longer cuts it to 32 bits.
- An unnamed `enum : type { ... }` can be declared inside a function.
- Compile time no longer doubles with each call nested in a later argument, as in `f(1, f(1, f(1, x)))`.
- `enum E : bool` is accepted.
- `__attribute__((aligned(N)))` on a parameter aligns it. It did nothing.
- Floating constants in static initializers and `_Static_assert` compare as floating values: `0.1 == 0.2` was true. `float` constants there are rounded to `float`.
- Two definitions of one function in the same later source of a host's program are an error. The second one won.
- `--emit=decls` crashed on a struct that points to itself. A struct or union behind a pointer is printed by its name, without its members.
- `cc_compile_file` and `cc_compile_string` keep a fatal error, such as a syntax error, with the other errors. Its text was lost.
- The first source that a host compiles can call the functions of the POSIX headers, such as `getpid`.
- `_exit` of `<unistd.h>` ends the call, not the host, in a VM made with `cc_new`.
- A static initializer in a host's program can hold the address of a library's variable, such as `environ`.
- `cc_call`, `cc_compile_string` and `cc_free` no longer hang while a guest thread runs a loop that never waits.
- `cc_call` works in a host function that guest code called. It overwrote the frames of the outer call, which then returned a wrong value.
- `cc_call` returns -1 after a failed compile and for a function that is only declared. It hung or crashed.
- "undefined function" and "undefined global" show the line that uses the name.
- A native build no longer reads one `const` struct array through the type of another.
- A static `_BitInt` stores only the bits of its type: `static unsigned _BitInt(20) f = -1;` held `0xffffffff`. Native builds read a wrong value, and under `cccc run` a compare-exchange or `memcmp` against it failed.
- Arithmetic on `_BitInt(8)` and `_BitInt(16)` wraps in native builds as it does under `cccc run`. `k + k` for an `unsigned _BitInt(8) k = 200` was 400 instead of 144, also in conditions and `switch`.
- A static `union` keeps all bytes of its initializer in native builds. `{0x12345678}` for `union { unsigned u; struct { char c; int i; } s; }` read back as `0x78`. Bytes from comptime code that no single member holds are an error; they were lost.
- A native build on Linux links libatomic for a program that only reads or assigns an `_Atomic` member misaligned by a packed struct. It stopped with `undefined reference to '__atomic_load'`.
- Arithmetic between a `_BitInt` and another integer gets the right type where they differ little in width: `(_BitInt(65))-3 < (1ull << 63)` was false, and `(unsigned _BitInt(63))1 - 2ll` was unsigned. At the same width the result has the standard type: `_BitInt(64) + 1l` is `long` in either order.
- Testing a value of more than 64 bits for true or false (`!x`, `x && y`, `x ? a : b`) keeps the operands and arguments next to it under `cccc run`. With `__int128 i = 0`, `g(two, !i)` got the wrong first argument.
- `(_Bool)` in a constant expression is 1 for every value but 0. `(_Bool)256` was 0, as was a value over 64 bits, and `static int k = (_Bool)&x;` held part of the address.
- Deeply nested expressions no longer stop with "out of temporary registers": assignments to bit-fields, structs and `_Complex` values from 5 to 8 levels, block calls, a loop variable as the left operand from 12, and calls that return `double` as the first argument of another.
- `cccc run` cleans up the right `cleanup` variables when a jump and a variable come from different sides of a macro. A `return`, `break`, `continue` or `goto` in a macro argument skipped the variable the macro declares, and a macro with its own loop or label cleaned up the caller's variable twice. A `goto` from a macro to a label in the function runs the cleanups too, and no longer warns.
- A `goto` back to a label between two `cleanup` variables cleans up the second one under `cccc run`.
- A macro call may be the value of a block that declares a `cleanup` variable, as in `GUARD(GUARD(x))`. It was an internal error.
- A `const` variable can be initialized from a statement expression or a block call: `const int k = ({ 42; });` was refused as an assignment.
- A jump out of a `cleanup` variable's own initializer, `int t CLEANUP = ({ if (c) return 1; 5; });`, does not clean it up: it has no value yet. `cccc run` and native builds both did.
- A `cleanup` function nested in the function that uses it works: `cccc run` crashed when it read its parent's variables, and native builds did not compile.
- `_Atomic` members that a packed struct misaligns no longer crash in native builds with gcc on aarch64.
- `cccc run -3` no longer reports `atomic_fetch_add` on a misaligned `float`, `double` or 16-byte `_Atomic` member.
- A block reads the right value from a `double`, `float` or `_Float16` variable it captures. `cccc run` gave garbage, while native builds were right.
- A captured `__int128`, 16-byte `long double` or over-aligned struct is aligned inside a block. `cccc run -3` reported an alignment error on Linux.
- A native build accepts a block that uses a `const` variable of the function around it, or a struct with a `const` member.
- A block without a written return type returns `int` for `return n;` with an `_Atomic int n`. It was an error to assign it to `int (^)(void)`.
- A native build reads a negative `_BitInt` from a static union that also has a bit-field or bytes. `{.a = -3}` for a `_BitInt(17) a` next to `unsigned x : 30` was 1073741821.
- A native build includes a nested function that quoted code defines, as in `Quote("({ int f(int a) { ... } f($1); })", v)`, and so does `--emit=lowered`. The C compiler stopped at the call to `f`.
- A native build uses the global in `int f(int z) { { extern int z; return z; } }`. It silently used the parameter. A parameter may also have the name of a typedef.
- A quoted function body can declare a variable with the name of a parameter in a native build: `{ int x = 2; return $1 * x; }` in a function that takes an `x`.
- A native build with gcc stops with `cccc/host layout disagreement` for every struct that gcc lays out differently. Members with a type such as `uint8_t` or `size_t` turned the check off, and the program read wrong values.
- A nested function can use an array with several runtime sizes, `int v[n][m]`, or a pointer to one, in a native build.
- A block or nested function in the body of a generated function can use that function's parameters. A block read 0 under `cccc run`, and native builds refused both.
- `atomic_int_fast16_t`, `atomic_int_fast32_t` and their unsigned forms are `long` on Linux, like the types in `<stdint.h>`.
- A block in a body quoted outside `WithFn(fn)` can read `fn`'s parameters. It read garbage.
- A native build accepts a pointer to an array with several runtime sizes, `int (*p)[n][m];`, without an initializer or in a block, and a typedef of such an array.
- `&v` in a block, for an array `int v[n]` from outside, is the address of the array in a native build. It was the address of the block's own pointer to it, so writes through it were lost.
- A native build of a `__block` pointer to a runtime-sized array, `__block int (*p)[n] = &v;`, no longer crashes.
- `__builtin_nan("0x123")` and its relatives keep the number, as in clang and gcc. A string that is not known while compiling goes to `nan()`; `__builtin_nans` refuses it.
- Code that uses `<cccc/checked.h>` compiles to the same bytecode every time. Variables for a count that is written late could swap their places on the stack.

## [0.43.0] - 2026-12-29

`<cccc/derive.h>` generates the functions you would otherwise write for every struct: comparing, hashing, ordering, printing, copying, freeing, getters and setters, range checks, and reading and writing it as JSON, text or bytes. `new` and `delete` put structs on the heap, and `--emit=cbmc` hands a program to a model checker.

Some code that compiled before is now an error:

- the overflow builtins and `ckd_*` with a `bool` or an enum as the result
- `sizeof`, `_Alignof` and `typeof` of a bit-field
- `@owned("n")` with the length in quotes, or a length that is no integer member
- an array whose element size is not a multiple of its alignment

### Changed

- The examples are flat files in `examples/`, named after their old folder (`examples/borrow_list.c`); `build_demo/` and `ccccl/` stay folders.
- The loose-test checker is `tools/testcheck.py`, run with `python3`, so `build.c` no longer builds a `testcheck` helper binary.
- **Breaking:** the overflow builtins and `ckd_*` refuse a `bool` or an enum as the result, as gcc and C23 do, and an operand that is no integer. Use an integer variable.
- **Breaking:** `sizeof`, `_Alignof` and `typeof` refuse a bit-field, as gcc and clang do. `sizeof(s.b + 0)` works, as does the declared type.
- **Breaking:** the length in `@owned(n)` is checked: it is the name of an integer member of the same struct. `@owned("n")`, in quotes, was accepted and ignored, and is an error now, as is a length on a parameter, result or local.

### Added

- **`new` and `delete`**, with `#include <cccc/new.h>`: `new Vec2(3, 4)` constructs a struct on the heap, `NULL` when memory runs out, and `delete v` calls its `destroy` method and frees it. Names of your own hide both words. See [new.md](docs/new.md).
- **Words as prefix operators**: `@operator("twice", prefix)` on a function, comptime ones included, makes `twice x` call it. A name in scope hides the word. See [macros-operators.md](docs/macros-operators.md#words).
- **`--emit=cbmc`** prints a program as C for the CBMC model checker, with `assert` as a property to prove and errors at your own file and line. See [cbmc.md](docs/cbmc.md).
- **`@equals`, `@hash` and `@dump`** generate `==`, a hash and printing from the members of a struct, with `#include <cccc/derive.h>`. They follow pointers marked `@owned` or `@content`, also inside a type, `char *@owned *names @owned(n)`, and use the functions a member's type has of its own. See [derive.md](docs/derive.md).
- **`@compare`** generates `<=>`, `<` and the other orderings for a struct, member by member or as `@compare_order(n)` and `@compare_desc` say. `T_compare` fits `qsort`. See [derive-compare.md](docs/derive-compare.md).
- **`@clone` and `@destroy`** copy and free a struct with everything its `@owned` members lead to, lists of any length included. A copy that runs out of memory is undone. `@free_with(fclose)` names another function for a member. See [derive-lifecycle.md](docs/derive-lifecycle.md).
- **`@to_string` and `@from_string`** on an enum give the name of a constant and the constant of a name. `EnumToString` and `EnumFromString` build the same in comptime code. See [derive-enum.md](docs/derive-enum.md).
- **`@to_string`, `@from_string` and `@text`** on a struct write the text of `@dump` into a buffer and read it back. A mistake is reported by its position. See [derive-text.md](docs/derive-text.md).
- **`@to_json`, `@from_json` and `@json`** write a struct as JSON and read it back, with `@json_name("key")` for its members. A member with a default may be missing. See [derive-json.md](docs/derive-json.md).
- **`@serialize`, `@deserialize` and `@binary`** write a struct as bytes that every platform reads alike, with what its `@owned` members lead to. Damaged data and data of another shape are refused. `Serialize` and `Deserialize` do the same for any type in your own macros. See [derive-binary.md](docs/derive-binary.md).
- **`@getters`, `@setters` and `@accessors`** generate `a.get_x()` and `a.set_x(b)` for the members of a struct or union. A setter refuses a value outside the member's `@range`, and one for an `@owned` member frees what it replaces. See [derive-accessors.md](docs/derive-accessors.md).
- **`@bitflags`** on an enum generates `E_set`, `E_clear`, `E_toggle`, `E_has` and `E_format`, and dumps, text and JSON name the combined constants: `READ|RUN`. See [derive-flags.md](docs/derive-flags.md).
- **`@range(min, max)`** on a member says which numbers it may have. `@validate` generates `a.validate()`, which names the first member out of range, and `@clamp` moves members back. Reading a struct as JSON, text or bytes refuses a number out of range. See [derive-validate.md](docs/derive-validate.md).
- **`@skip`** leaves a member out of every generated function, and `@skip("json", "equals")` out of the ones it names. See [derive.md](docs/derive.md#leaving-members-out).
- **`@content` and `@content(n)`** mark a pointer member whose target, a string or `n` elements, is part of the struct's value without being owned. See [borrow.md](docs/borrow.md#saying-who-frees-it).
- **Generated functions**: `AddAttribute` makes a function weak (`gnu::weak`) or an operator (`cccc::operator("==")`). `TypeOperator(ty, "==")` and `TypeMethod(ty, "hash")` find the functions a type has, `TypeStaticMethod` a static one, and `TypeMethodSoFar` a method that may still be defined later. `MemberDefault(m)` is the default value of a member, and `TypeBitWidth(ty)` the width of an integer type. `TypeIsVector(ty)`, `TK_COMPLEX`, `TK_NULLPTR`, `TK_BITINT` and `TK_FLOAT16` tell more types apart, and `MakeMarked(ty, "noescape")` puts a mark on a parameter. See [macros-api.md](docs/macros-api.md).

### Fixed

- A comptime call works as the length of a `static` array inside a function: `static int z[FOUR()];`.
- `MacroErrorAt`, `MacroWarningAt` and `MacroNoteAt` on quoted code, and so the borrow checker, report the line of the call that made it instead of `<quote>:1`.
- A floating-point comparison whose result is unused, such as `f < 9;`, no longer makes later zeros read as 1 under `cccc run`.
- `$1` in quoted code acts as the argument written in its place. A bit-field keeps its promotions and cannot have its address taken, `0` works as a null pointer, constants work as array lengths and `case` labels, and `$1` works in a `^{ ... }` block. An argument with loops, labels or variables of its own can be used more than once; the result was wrong under `cccc run`. See [macros-quoting.md](docs/macros-quoting.md#quasi-quoting).
- A `static inline` function called only from quoted code, a block or a cleanup function is compiled. Under `cccc run`, the call hung, crashed or gave a wrong value.
- A `struct`, `union` or `enum` in a header that several files include is one type in all of them when it has a tag or a `typedef` name. Quoted code that passed a pointer to one was refused.
- `TypeBase` gives the type of the parts of a `_Complex` type instead of `NULL`.
- An array whose element size is not a multiple of its alignment, such as `I a[2]` for an `int` typedef aligned to 16, is an error, as in gcc. Its elements were misaligned under `cccc run`, and native builds failed in the C compiler.
- `~x` and `-x` on a `_BitInt` below 64 bits keep its type and width, and constant expressions wrap to it: `~(unsigned _BitInt(7))127` is 0.
- A custom mark on a method written in a struct runs once, after its body, instead of on a generated declaration too. A `@trusted` method is trusted in the methods above it.
- `__builtin_add_overflow`, `__builtin_sub_overflow`, `__builtin_mul_overflow` and `ckd_*` give the exact answer for every integer type up to 128 bits. They were wrong under `cccc run` for `__int128`, for a signed and an unsigned 64-bit operand together, and for a `_BitInt` result, which was wrong in native builds too. They no longer overwrite earlier arguments when used as an argument of a call, `--safety` checks the result pointer, and an array can be the result.
- Converting the `int` a function returns to `__int128` or a `_BitInt` wider than 64 bits no longer crashes under `cccc run`.
- `-Wall` no longer warns about correct code: `printf` conversions with flags (`%+.3f`, `%-5d`), string literals and arrays for `%s`, signed values for `%x` and `%u`, `bool` and enum values for `%d`, `%*d` in `scanf`, an integer converted to `bool`, and `memset(&p, 0, sizeof(p))` for a pointer `p`.
- A native build of several files can use `__builtin_memcpy`, `__builtin_strlen` and the like without `<string.h>`.
- `--emit=lowered` includes the functions an attribute handler publishes, and defines a type of an emit block once.
- `GetType` in a file-scope generator works for a struct with methods or operators in its body, and the marks on the type and its members run once, not twice.
- A comptime function that causes another one to run, as `GetType` does for a struct with methods, keeps its local variables.
- A syntax error in a quoted template no longer makes the compiler read freed stack memory as it exits.
- `MakeFunction` for a function the file has already declared no longer doubles its parameters.
- A custom attribute on a struct declared inside a function, `@mark struct Local { ... };`, is an error like the other local forms, instead of being ignored.
- `setpayload` and its variants, constant expressions that overflow 64 bits, and pointers in the initializer of a packed struct no longer depend on undefined behaviour of the compiler that built cccc.

## [0.42.0] - 2026-12-28

Structs get methods, constructors, keyed arguments with defaults, and operators, each from a header of its own that a program includes when it wants it. Attributes have one spelling, `@name`, and packed bit-fields are laid out as the system compiler does.

Some code that compiled before is now an error, or changes meaning:

- defining an operator without `<cccc/operators.h>`, and `<=>` in comptime code
- an unknown `@name` or `[[cccc::name]]`
- a name or a value inside a type name, as in `sizeof(T(x))`
- structs with a `packed` member, or with bit-fields under `packed` or `#pragma pack`, change size
- an assignment to a bit-field narrower than 32 bits is an `int` in arithmetic

### Added

- **Methods**: with `<cccc/methods.h>`, functions written in the body of a struct or union, or marked `@method`, are called as `v.len()` and `p->len()`. `static` ones and `@static_method` functions are called as `Vec2.make(1, 2)`, and `T.f(...)` reaches every method. See [methods.md](docs/methods.md).
- **Keyed arguments and defaults**: with `<cccc/arguments.h>`, `f(1, .c = 3)` names the parameter an argument is for, and `int f(int a, int b @default(a + 1))` lets a call leave `b` out. Both work for functions, methods and `T.f()`, in `cccc run` and native builds.
- **Constructing structs**: with `<cccc/constructors.h>`, `Vec2(3, 4)` and `Vec2(.y = 1, .x = 2)` build any struct or union typedef, also at file scope. `int y = 0;` or `int y @default(0);` in a struct gives a member a default for such calls, and `@ctor` makes `T(...)` call a function of your own. See [constructors.md](docs/constructors.md).
- **Operators on structs**: with `<cccc/operators.h>`, `@operator("+")` makes a function `a + b` for a struct or union. All of C's arithmetic, comparison and unary operators and `[]` can be overloaded; `+=`, `++`, `!=` and `<` follow from them. See [operators.md](docs/operators.md).
- Operators can be written in a struct's body, `Num operator+(Num a, Num b) { ... }`, with `<cccc/methods.h>` and `<cccc/operators.h>`.
- `TypeSame(a, b)` compares two types in compile-time code, ignoring qualifiers.
- `NodeIsConstant(node)` tells comptime code whether an expression is constant.
- `RegisterMethod`, `RegisterStaticMethod` and `RegisterConstructor` do what `@method`, `@static_method` and `@ctor` do, from comptime code.
- Attribute handlers take two new options: `tokens` leaves the arguments unparsed, for `AttrTargetTokens`, and `before_body` runs the handler before a function's body is parsed.
- `[[cccc::comptime(struct_functions)]]` handles functions written in struct bodies.
- Every attribute cccc knows is spelled `@name` or `[[cccc::name]]` too, as in `@packed struct S { ... };` or `@format(printf, 1, 2)`, and reaches the host compiler in its own spelling. `@packed` and `@aligned(N)` apply to a definition from before `struct`, after it or after the closing brace.
- `TokExpectType(c)` takes a type name from a token cursor, and `TokRename(t, name)` makes an identifier at another token's position.

### Fixed

- A name or a value inside a type name is an error, as in clang and gcc. `sizeof(T(x))` and `typeof(T(1, 2))` were read as the type `T`, and `int (a 5);` declared `a`.
- A parameter written as a function without a name, as in `int apply(int (int), int x)`, keeps its function type.
- A function marked `@operator` works in a file with `<cccc/borrow.h>`, `<cccc/checked.h>` or `<cccc/safec.h>`. It was reported as undefined, or not declared in native builds.
- After an error in a function's body, the REPL forgets that function and its locals.
- The REPL and debugger expand an operator bound to a comptime function, also inside a function typed at the prompt.
- Passing `$1` on to a comptime call inside `Quote` no longer crashes the compiler.
- A comptime call or operator in a `{ ... }` block of a `Quote` template no longer crashes the compiler.
- `constexpr int k = f();` accepts a comptime call that expands to a constant.
- A header with a function that uses a custom operator, as in `a **. 2`, builds natively. The host compiler was given the header as written.
- A global whose value is a struct literal with a comptime call in it, as in `V g = (V){1, two()};`, no longer crashes the compiler.
- A `constexpr` object takes a struct literal as its value: `constexpr V v = (V){1, 2};`.
- Two files that include a header holding both comptime code and a `static` function or variable build natively in one command. The host compiler reported a redefinition.
- A local whose address only comptime code takes, as in `Quote("&$1", v)`, stays valid in a call in a `return`. `cccc run` could give a wrong result, and `-3` a false `DANGLING STACK POINTER`.
- `++`, `--` and `op=` on a member of an anonymous struct or union change that member in native builds. They wrote over the start of the enclosing struct.
- `packed` on a single member packs it: `struct { char c; int x __attribute__((packed)); }` is 5 bytes, as in clang and gcc, not 8. An `aligned(N)` that comes from a member's typedef no longer survives `packed`. **Such structs change size.**
- Bit-fields of `packed` and `#pragma pack` structs are laid out back to back, as in clang and gcc: packed `struct { int a : 3; int b : 30; int c : 5; }` is 5 bytes, not 9. **Such structs change size.**
- Reading or writing a bit-field of such a struct touches only its own bytes. `-2` and `-3` stopped correct programs with an `ARRAY BOUNDS ERROR`, and a write also rewrote bytes after the struct.
- Writing a `_BitInt` bit-field under `cccc run` keeps the bit-fields that share its bytes.
- An assignment to a bit-field yields the field's new value, and `++` and `--` after one yield its old value, also where the value does not fit the field: `x = (s.f = 5)` on a 3-bit `int` gives -3, not 5. `cccc run` was wrong for every form, native builds for `s.f++` and `s.f--`.
- Native builds keep a cast that changes how arithmetic reads a value. `(long long)s.f << 40` on a `long long f : 20`, and `~(unsigned)c >> 4` on an `unsigned char`, lost theirs and gave wrong results.
- `cccc run` passes an argument computed from a floating value, as in `f(x, (long)d)` or `f(x, d > 1)`, without overwriting an earlier `double` argument. **Such calls silently got a wrong first argument.** `a() == b()` on `_Complex` results compares both values.
- An unnamed bit-field counts towards the size of a union, as in clang and gcc, and a bit-field of a `_BitInt` wider than 128 bits counts with its own width, not its type's. **Such unions change size.**
- A typedef that raises the alignment of a struct, union or enum, as in `typedef struct { char c; } T __attribute__((aligned(16)));`, works in native builds. They stopped with a layout error. So do several typedefs of one struct with different alignments.
- A typedef of a struct, union or enum that a header defines without a tag, as in `typedef div_t DT;`, is the same type in native builds. The host compiler rejected assignments between the two.
- A `const` local of an over-aligned struct typedef builds natively.
- An aligned enum definition keeps its alignment in native builds with clang.
- Local structs without a tag that differ only in their bit-field widths or packing stay separate types in native builds. The second one silently got the layout of the first.
- A static union whose bit-fields have different widths keeps its value in native builds.
- `aligned(N)` on a struct with an unnamed bit-field, as in `struct __attribute__((aligned(2))) { char c; int : 0; }`, reaches the host compiler. The native build stopped with a layout error.
- An emit block in a header reaches `--emit=lowered` output once. The block was printed below the `#include` of its header, which the host compiler reported as a redefinition.
- An emit block or `#include` inside `#ifdef __CCCC__` in the main input reaches `--emit=lowered` output without the `#ifdef`, which hid it from the host compiler.
- Header code inside `#ifdef __CCCC__` works in native builds. The host compiler reported it as undeclared, or silently used the header's `#else` version.
- A header can include a `<cccc/...>` header without using anything from it. Native builds failed because the host compiler could not find the file.

### Changed

- **Breaking**: defining an operator with `[[cccc::operator(...)]]` needs `#include <cccc/operators.h>`, or `--plugin=operators`.
- **Breaking**: `__cccc_compare` and putting `[[cccc::operator(...)]]` on a builtin's name are removed. `<=>` is a comptime function in `<cccc/operators.h>`, so comptime code writes `(a > b) - (a < b)`.
- `^^name` is built in and needs no include.
- **An unknown `@name` or `[[cccc::name]]` is an error**, not a warning, so a misspelled mark, or one whose library is not included, is no longer ignored.
- **An assignment, `++`, `--` or comma that yields a bit-field has the bit-field's type in arithmetic**, as in gcc and mostly clang: `int` when the field is narrower than 32 bits, whatever its declared type. `(s.f = 3) << 40` needs a cast to `long long`.

## [0.41.0] - 2026-12-27

A general release: SIMD vector operators in native builds, `<pthread.h>`, repetition in syntax macros, a debugger that steps by source line, and many fixes to native builds, `cccc run` with several files and the `-2` and `-3` checks.

Some code that compiled before is now an error, mostly because it crashed or gave wrong results:

- a struct, union or vector as a condition, and `switch` on anything but an integer
- access to a member of an `_Atomic` struct or union
- `static int a[n];`, and other arrays that need a constant length
- a nested function used as a pointer, or called from a block outside which it is defined
- `case 1.5:`
- vectors whose element count is not a power of two, or with `_Bool`, enum or `_BitInt` elements
- unknown or wrong options in a test's or a hook's attribute

### Added

- **Repetition in syntax macro patterns**: `$( ... )*`, `+` and `?`, with an optional separator and nesting, as in `syntax("sum($( $x:expr ),*)")`. A repeated capture reaches the handler as a `TokenSeq *`. See [macros-syntax-repeat.md](docs/macros-syntax-repeat.md).
- **Repetition in token quotes**: `` `enum ${n} { $( ${v} ),* };` `` writes the group once for each entry of the list `v`.
- **`<pthread.h>` and `<sched.h>`**, in the VM and native builds: threads and their attributes, mutexes, condition variables, read-write locks, `pthread_once`, keys, and on Linux barriers, spinlocks and the timed locks. The objects are the host's, so a lock can be shared with a C library, and `-fthread-safety` follows the calls. See [threading-pthread.md](docs/threading-pthread.md).
- **`pthread_cancel`** and cleanup handlers. In the VM a thread blocked in a sleep or a condition wait ends within about 20 ms; one blocked in `read` or another host call ends once that call returns.
- The borrow checker knows the `<threads.h>` and `<pthread.h>` calls: `mtx_lock(m)` on a borrowed `m` was an error in `@borrowed` code.
- `atomic_exchange`, `atomic_compare_exchange_*` and compound assignment (`d += 1`, `d++`) work on every `_Atomic` type: floating, `_Complex`, `__int128`, structs and unions. They were compile errors for anything but 1/2/4/8-byte integers and pointers.
- `atomic_fetch_add` and `atomic_fetch_sub` take floating types, as in clang.
- GCC's generic `__atomic_load`, `__atomic_store`, `__atomic_exchange` and `__atomic_compare_exchange`, which take their values by pointer.
- `auto int g(int);` in a function declares a nested function ahead of its definition, which mutually recursive ones need, as in GCC.
- Custom attributes may follow a `*` in a type name: a cast, `sizeof`, `_Generic`, `typeof`, `va_arg` or a compound literal. A cast to a marked pointer, `(int *@array @count(n))p`, is checked like a cast to a typedef with those marks. Handlers see the new target kind `ATTR_TARGET_TYPE_NAME`.
- `__attribute__((malloc(fn)))` and `malloc(fn, n)`, which name the function that releases the result. Lowered C passes them on to gcc 11 and later, for its `-Wmismatched-dealloc`.
- **The debugger's `print` takes any C expression**, such as `print arr[i] + 1`, `print *p->next` or a call, evaluated in the selected frame. `print g + 1` printed `g`. A crash in the expression, or in a breakpoint's condition, ends only the expression. `watch`, `rwatch` and `awatch` take anything with an address: `watch p->next->v`.
- **Vector operators.** Arithmetic, bit operators, shifts, comparisons, casts and compound assignment on `vector_size` types work in a native build, with either host compiler. `cccc run` refuses them. See [vectors.md](docs/vectors.md).
- Vectors as parameters, results, block captures and `...` arguments, in a native build.
- `__builtin_shufflevector` and `__builtin_convertvector`, in a native build.
- The inner braces of a `vector_size` vector inside a struct or an array may be left out: `struct { i4 v; } s = {0};`.
- `NK_VECTOR_OP` and `VectorOp(n)` show a vector operation to comptime code, and `MakeBinary`, `MakeUnary` and `MakeCast` build one.

### Changed

- **Loading `checked.h` or `borrow.h` takes about 23% less time** (0.145 to 0.112 seconds for an empty program on an Apple M1).
- `vector_size` refuses an element count that is not a power of two, and `_Bool`, enum and `_BitInt` elements, which not every host compiler accepts.
- The elements of a `const` vector cannot be assigned.
- The debugger's `print` and watch commands take an address only as `0x...`; `print 10` is the number 10.
- **The debugger's `step` and `next` move by source line.** They moved one VM instruction, about ten to a line. The new `stepi` (`si`) and `nexti` (`ni`) do that.
- **A struct, union or vector is an error as a condition**, and as an operand of `!`, `&&` or `||`. It compiled without a message, and the VM tested its address, so it was always true. `switch` on anything but an integer (a struct, a floating value, a pointer) is an error too.
- **`_Atomic` objects have the system compiler's size and alignment.** An `_Atomic` struct, union or `_Complex` of 2, 4, 8 or 16 bytes is aligned to its size, and on macOS one of 3, 5–7 or 9–15 bytes is padded to the next of those. A native build stopped with a layout error on such a member and used a wrong `sizeof` elsewhere. Building with a compiler that disagrees is now an error for any use of the type.
- **Accessing a member of an `_Atomic` struct or union is an error**, as in clang. C leaves it undefined, and a native build with clang gave wrong values without a message. Copy the struct to a plain one first; `sizeof l.a` and `typeof(l.a)` still work.
- A `static` array in a function, an array member of a struct or union, an array compound literal and an array type named at file scope must have a constant length. `static int a[n];`, `struct { int a[n]; }` and `(int[n]){}` compiled and crashed when used.
- A function returning a struct whose end can be reached gives a `-Wreturn-type` warning and returns zeros, like a scalar one. It was an error.
- `-Wreturn-type` warns about a `noreturn` function that can return.
- `-Wdiv-by-zero` warns about an integer `/` or `%` by a constant zero in code that can run. It is on by default; `-Wdivision-by-zero` is an alias.
- `cccc.h` no longer defines `CCCC_WARN_NULL_DEREFERENCE`, `CCCC_WARN_RESTRICT`, `CCCC_WARN_ARRAY_BOUNDS`, `CCCC_WARN_STRINGOP_OVERFLOW` and `CCCC_WARN_STRINGOP_TRUNCATION`. Nothing reported these warnings; their `-W` names are still accepted.
- Mistakes in a test's or a hook's attribute are compile errors: an unknown option (`test(retrun = 3)`), a value of the wrong kind, an option given twice, a missing comma, parameters on the function, and an attribute on something that is not a function. They were ignored.

### Fixed

- **The main thread's `_Thread_local` variables keep their values for the whole program under `cccc run`.** A value a constructor stored was gone in `main`, and one `main` stored was gone in `atexit` handlers, `tss` destructors and destructors. In test mode a `test_setup` hook's value was gone in its test. `cc_call` keeps them from call to call, as it does globals.
- **`cccc debug` runs exit handlers, destructors and constructors.** It ran `main` again in place of each, so a program that called `atexit` never ended. Breakpoints stop in the ones that run after `main`.
- **`cccc debug` stops in functions a library calls back**, such as a `qsort` comparison. Breakpoints, watchpoints and steps were ignored there without a message, and a fault stopped at the library call instead of its own line.
- **A breakpoint on a function or its first line sees the function's own parameters.** `print n` and `break f if n == 3` read the caller's `n` there. The program stops just after the frame is set up.
- **The debugger's `watch` stops at every change of a variable.** It missed `x = 1` on a local, atomics, struct copies, library functions such as `strcpy`, and changes past the first 8 bytes of an array or struct. `rwatch` and `awatch` missed most reads of a local. The report shows the old and new value and the line that made the change, not the next one.
- A watchpoint on a local ends when its function returns: the program stops in the caller. It kept watching the address, where other functions put their variables. `delete watch <n>` deletes one by hand.
- The debugger that opens on a crash says that a local is in a register; `print` showed a stale value from memory.
- The debugger's `print` and `watch` read a struct or union parameter and a `__block` variable. They read the pointer to it as its contents.
- **`finish` runs until the function returns.** It stopped in the next function called, in another thread, or after one instruction at a function's entry. After `up` it leaves the selected frame.
- `next` over a recursive call no longer stops in the inner call, the first `step` after a breakpoint moves, and `break main` at the first stop no longer stops there a second time.
- **The debugger's `fix` replaces a function of any file.** It refused all but the last file's, which with `--plugin` was the plugin. `fix a.c:helper` picks one of several, and the new body sees its own file's names, types and macros. Embedders pass the same to `cc_debug_fix`.
- `fix` refuses a body that uses an undeclared name; it accepted it and the function returned garbage. A breakpoint condition that does not compile shows the compiler's error.
- **The debugger tells apart same-named statics of several files.** `print`, `watch`, a condition, `return <expr>` and `break <function>` use the paused function's own file first; they silently used the last file's. `break a.c:helper` names a function of one file, and in `break a.c:5` an exact file name wins over `data.c`.
- `watch` takes a variable whose name reads as a hexadecimal number, such as `box`, and `return <expr>` refuses a struct where a number is expected.
- **A native build keeps the conditionals of an emit block.** `#ifdef _WIN32` around `#include <windows.h>` was dropped and the include kept, so the build failed on other systems.
- **An emit block keeps the order of its lines in `--emit=lowered`.** Its directives came after its declarations, so an `#ifdef` around a declaration guarded nothing. A directive inside a function or struct body of a block compiles; it was an error naming `__builtin_emit_line__`.
- An emit block holding a directive loads in the REPL, typed or `:load`ed, and in a file that `reload` or `--watch` reads again. It was an error naming `__builtin_emit_line__`.
- `cccc debug` on a program with comptime code shows the program's own lines. Locations and `break <line>` could name lines of a comptime function or of `<cccc/checked.h>`.
- `[[...]]` and `@name` may stand between a declarator's name and its brackets: `int a [[maybe_unused]] [3];`, `int f [[nodiscard]] (int);`, `char s @ntarray [8];`. It was a syntax error.
- `__builtin_object_size` keeps its result when the function declares another function after it, `int f(int);`. It gave -1 in the VM.
- **A nested function used as a pointer, or called from a block outside which it is defined, is a compile error in the VM too.** The call passed the wrong arguments or the wrong frame, so `qsort` with a nested comparison crashed.
- `auto` beside a type is a storage class in C23 mode: `auto int x = 42;`, `int auto x`, `for (auto int i = 0; ...)`. It was an error.
- `--safety=tagging` (`-3`) reuses the blocks freed longest ago when the heap is full. A program that allocated and freed often got `NULL` from `malloc` once every block had been used.
- `--safety=types` (`-2` and up) no longer reports a member read next to a bit-field that was just written.
- `--safety=alignment` (`-3`) accepts a member of a packed struct accessed by name, such as `p.i`, `q->i++` or `p.a[i]`. A pointer to such a member, `int *ip = &p.i`, is still reported when it is used.
- `(void)g;` on a global or `static` variable is not a null pointer dereference under `-2`, and `(void)t;` on an unset local is not an uninitialized read.
- `--safety=leaks` (`-1` and up) lists only what the program allocated. Every program including `<cccc/checked.h>` got a report about compile-time allocations.
- **`-3` no longer reports invalid pointer arithmetic on a local array** because an ended function took the address of a local there, or because another local starts where the array ends (`e = arr + 4; e--`).
- **`-3` no longer reports a dangling stack pointer for live memory** that sits where an ended function had a local: a struct passed or returned by value, variadic arguments, compound literals, block captures, `_Complex`, wide `_BitInt` and arrays used as values.
- **A runtime error in a callback, an exit handler, a constructor or a thread ends the program with status 255.** It was printed and then ignored in `qsort`, `bsearch`, `call_once`, `tss_create` destructors, `atexit` handlers, constructors, destructors and `thrd_create` threads, and the program carried on and exited 0. The remaining `atexit` handlers and destructors still run. In a callback on a library's own thread the status was 1 and no handler ran.
- **`cccc run` with several files keeps their statics apart in initializers.** `static int (*g)(void) = f;` or `static int *p = &v;` could point to another file's static of the same name, without a message.
- `cccc run` with several files: a `static` function no longer hides a library function of the same name from the other files (`undefined function: read`), and a global function named like a library one (`abs`, `malloc`) is called from every file. The others called the library's. Calls made inside the library itself still use its own version.
- **`thrd_exit` in `main` waits for the program's other threads** before the exit handlers run, as C requires and a native build does. `cccc run` ended the program at once. A plain `return` from `main` still ends everything. `thrd_join` works on `main`'s handle.
- A thread still running when the program ends no longer reads the VM while it is torn down.
- `error_count` on a negative test is checked. Any count passed.
- `atomic_load` and `atomic_store` on a `_Complex` object compile for the VM.
- `-3` no longer reports a dangling pointer for an atomic operation on a live local variable.
- Option values of a test may be macros (`timeout = LIMIT`) and joined strings.
- `typedef int T; _Atomic T x;` keeps `_Atomic` in a native build. It was emitted as a plain `T`, so reading and assigning `x` was not atomic there.
- `__atomic_store_n` on a plain struct of 3, 5–7 or 9–15 bytes wrote past it in a native build with clang.
- A global `_Atomic` struct with a brace initializer compiles in a native build with clang.
- `--testing` with another mode (`run`, `debug`, `-o`, ...) shows each compiler warning once instead of twice.
- `-Wreturn-type` follows control flow. Functions ending in a call to a `noreturn` function, an endless loop, a complete `switch`, a `goto` or a comptime call that expands to a `return` no longer warn, and those returning a struct compile.
- `T a[n] = {};` clears the array when `n` is known at run time. Its elements kept whatever the memory held, such as the values of the previous pass of a loop.
- An element of an `_Atomic` array, and `p[i]` through an `_Atomic` pointer, is read and assigned atomically in a native build. It was a plain access.
- An element of a `volatile` array, and `p[i]` through a `volatile` pointer, stays `volatile` in a native build. The host compiler could drop or merge such reads and writes.
- Atomic operations on an array element (`a[i] += 1`, `atomic_fetch_add(&a[i], 1)`) compile to instructions in a native build with clang. They called libatomic.
- A division by zero in a constant expression is an error only where C requires a constant. `char x = 1/0;`, `c << (1/0)` and a local `int a[1/0];` did not compile, nor did `if (1/0)` under `-Wall`. A condition with a `_BitInt` wider than 128 bits also failed under `-Wall`.
- `LLONG_MIN / -1` and `LLONG_MIN % -1` in a constant expression could crash the compiler on x86-64.
- A local `_Atomic` struct or union with a brace initializer (`_Atomic struct S s = {5, 6};`) keeps its value in a native build with clang. It read as garbage.
- **A `_Complex` value assigned through an address that calls a function is stored.** `*at() = z * 2;` stored whatever the call left in the registers under `cccc run`.
- An expression nested or chained too deeply, such as a sum of 50,000 terms, is an error, `nesting too deep`, wherever the limit is reached. It crashed the compiler.
- `c ? "a" : "b"` has the type `char *`, so passing it as one no longer warns about a discarded `const` under `-Wall`.
- In a native build of several files, a GNU inline-only function with the name of a library function, such as `abs`, serves its own file only. It replaced the library's in every file.
- Atomic access to an `_Atomic` member that a packed struct misaligns no longer faults in a native build with clang on aarch64: `p.a[i] = 3`, `p.a *= 3`, `atomic_fetch_add(&p.f, 1)`.
- **`return f(2);` passes an `__int128` or wide `_BitInt` argument under `cccc run`.** `f` read whatever its own frame held there.
- In a native build, two negative `_BitInt` values wider than 128 bits compare in the right order.
- **A `switch` on an `__int128` or a `_BitInt` over 64 bits works**, with labels and ranges of up to 128 bits. It always took `default` under `cccc run`, a native build cut labels to 64 bits, and over 128 bits it did not compile.
- `case 1.5:` is an error, as in clang and gcc. It meant `case 1:`.
- A block that captures a run-time-length array compiles in a native build. It shares the array, as under `cccc run`.
- What a compile-time header includes above the line that makes it one, such as a `#include "part.h"` first in a header with a `@comptime` function, reaches native builds and generated C. So does a header it includes from its own folder.

## [0.40.0] - 2026-12-25

A borrow checker arrives as a library: include `<cccc/borrow.h>` and use after free, double free and leaks are compile errors, with nothing added at run time. `<cccc/safec.h>` lets code written with safe-c's pointer marks use it together with checked pointers.

### Added

- A borrow checker. With `#include <cccc/borrow.h>` or `--plugin=borrow`, use after free, double free, leaks and null or unset pointers are compile errors, on paths that never run too. `@owned` and `@nullable` say who frees a pointer. Code marked `@borrowed` is refused where it cannot be proven, and `@unsafe` lifts that. Pointers read out of a struct end when their owner is freed, and in `@borrowed` code when a call may free it: `const` parameters say that it does not. Array elements are followed while their index stays the same. Two of them are told apart by a constant distance, by a test such as `if (i != j)` or `while (i < j)`, and by loops such as `for (j = i + 1; ...)`. Storing to one element leaves what is known of a different one, so freeing that twice is still reported. A pointer that a function returned is tied to its arguments: `@from(v)` on the result names them. Freeing a struct, or leaving a local one, while its `@owned` members still hold something is an error, and so is handing on a struct whose member was already freed. A copy of a struct shares what the original points to, and a struct that a function returned is followed like a pointer. A pointer to a local ends with the local's scope. `@borrowed` code may not keep a pointer it was only lent, and `@noescape` promises that a call does not. `--plugin-opt=borrow=warn` reports warnings. See [docs/borrow.md](docs/borrow.md).
- `<cccc/safec.h>` (or `--plugin=safec`) gives [safe-c](https://github.com/safe-c-project/safe-c)'s pointer marks a meaning: `__counted_by(n)`, `__ended_by(end)`, `_Owned`, `_Nullable`, `_Take` and others are checked by checked pointers and the borrow checker. Marks without a match warn once each. See [docs/safec.md](docs/safec.md).
- `@unsafe` on a function or block also lifts the rules of checked regions; run-time bounds checks stay.
- Analysis passes (`PASS_ANALYSIS`) read every function as written, before any function pass changes it. See [docs/macros-passes.md](docs/macros-passes.md).
- Comptime helpers: `MacroReportAt` reports an error and goes on, `MacroNoteAt` adds a note to the next report, and `ObjIsLocal`, `ObjCleanup`, `NodeIsDeclGroup`, `NodeDeclCount`, `NodeDeclAt` and `CallIsNoreturn` read declarations and calls.
- The arguments of an attribute on a function can name its parameters, before the function or after its parameter list. `FnHasAttr`, `FnAttrArgCount` and `FnAttrArg` read the attributes of a function. See [docs/macros-attributes.md](docs/macros-attributes.md#function-attributes).

### Changed

- `abort`, `exit`, `_Exit`, `quick_exit`, `thrd_exit` and `_exit` are declared `noreturn`, as in the C standard.
- Function passes visit functions in the order the source defines them.

### Fixed

- `MacroUserWarningAt` and `MacroWarningAt` without a node report where the comptime call is written, instead of no place.
- `NodeType` of a node built with `MakeMember` or `MakeUnary(NK_DEREF, ...)` is its type, not `NULL`.

## [0.39.0] - 2026-12-24

Checked C returns as a library: include `<cccc/checked.h>` and annotated pointers and arrays are bounds-checked in the VM and in native builds. The release also adds POSIX headers, a race checker that follows real thread ordering, and many fixes to reload, the REPL and comptime code.

### Added

- Checked pointers. With `#include <cccc/checked.h>` or `--plugin=checked`, every access through a pointer marked `@single`, `@array` or `@ntarray` is checked against its `@count`, `@byte_count` or `@bounds`. Bounds follow assignments, calls, returns, member stores, and calls through function pointers and blocks; a count changed after its pointer was stored is checked too. The `assume_` and `dynamic_` casts and `@bounds(unknown)` cover the rest. See [docs/checked-pointers.md](docs/checked-pointers.md).
- Checked arrays: `int a[3] @array` or `int a _Checked[3]`, and `@ntarray` or `_Nt_checked` for terminated ones, rows and variable-length rows included. See [docs/checked-pointers-arrays.md](docs/checked-pointers-arrays.md).
- With checked pointers, `memcpy`, `read`, `snprintf`, `strcpy` and other libc calls are checked with no annotation, by name or through a pointer, and `malloc`, `calloc`, `realloc` and `aligned_alloc` results have a known size. See [docs/checked-pointers-libc.md](docs/checked-pointers-libc.md).
- With checked pointers, a static initializer whose constant bounds overrun what it points at is a compile error.
- Checked regions: `@checked`, `_Checked`, `#pragma cccc checked begin` or `#pragma CHECKED_SCOPE on` refuses unchecked pointers, arrays, casts and conversions. `--plugin-opt=checked-regions=warn` makes them warnings, and `--plugin-opt=checked-calls=warn` or `=error` reports calls to functions with plain pointers unless they are `@trusted`. See [docs/checked-pointers-regions.md](docs/checked-pointers-regions.md).
- Named regions: a comptime library declares one with `[[cccc::comptime(region("name", "on", "off"))]]` and asks with `NodeRegion` and `ObjRegion`. See [docs/macros-regions.md](docs/macros-regions.md).
- POSIX headers over the host's libc: `<unistd.h>`, `<fcntl.h>`, `<dirent.h>`, `<spawn.h>`, `<ftw.h>`, `<glob.h>`, `<search.h>`, `<sys/types.h>`, `<sys/stat.h>`, `<sys/wait.h>`, and the POSIX extras of the C23 headers (`getline`, `popen`, `setenv`, `strtok_r`, `clock_gettime`, the `E*` codes, `PATH_MAX`). Comptime code can call them under the `fs` and `process` classes. See [docs/posix.md](docs/posix.md).
- `-ffreestanding`: the program gets no library functions unless it defines them or links them with `-l`. It replaces `-fno-stdlib`.
- A host call that blocks no longer holds up the program's other threads.
- Custom attributes on local variables, on members of structs declared inside a function, and on the parameters of function types, block-scope prototypes, nested functions and block literals. Arguments can name later declarations or the object itself, and `words("unknown")` accepts bare words.
- Variable passes (`PASS_VARIABLE`) run on every initialized static variable, and read its initializer with `VarInitTarget`, `VarInitAddend`, `VarInitInt` and `VarInitExprs`.
- Passes run in live sessions: on what is typed or `:load`-ed at the REPL, and on what `:reload`, `--watch` and the debugger's `fix` replace. `__CCCC_REPL__` is defined at a prompt.
- Comptime helpers: `NodeChildren`, `NodeChildCount`, `NodeChildAt`, `NodeParamIndex`, `NodeSiblingName`, `NodeIsRmwAddress`, `NodeIsExplicitCast`, `FnParent`, `ObjIsCaptured`, `ObjInSystemHeader`, `ObjIsCompoundLiteral`, `ParamArrayBound`, `TypeIsVolatile`, `TypeIsAtomic`, `TypeUnqualified`, `TypeInSystemHeader`, `TypeVlaLen`, `TokFromSystemMacro` and `MacroUserWarningAt`.
- `TypeReturnType`, `TypeParamCount`, `TypeParamAt`, `TypeIsVariadic`, `CallCallee`, `CallArgCount`, `CallArgAt` and `CallSetArg` accept block types and block calls, and `TypeKind` has `TK_BLOCK`.
- `[[cccc::operator("<~>", infix, 100, none)]] __cccc_compare;` gives a builtin (`__cccc_compare`, or `__cccc_reflect` as a prefix operator) a spelling of your own.

### Changed

- `<=>` and `^^` need `#include <cccc/operators.h>`. `__cccc_compare(a, b)` and `__cccc_reflect(Name)` work without it.
- The embedding API is one header, `src/core/cccc.h`. A host still includes `"cccc.h"`, with `-Isrc/core` instead of `-Isrc`.
- Converting an integer to a pointer, or back, without a cast is an error. `-Wno-error=int-conversion` makes it a warning.
- Converting between incompatible block types, or between a block and another pointer or an integer, is an error. `-Wno-error=incompatible-pointer-types` and `-Wno-error=int-conversion` make it a warning.
- Comptime code sees macros as they are where it is written, and each input file has its own. Code that uses a macro before its `#define`, after its `#undef`, or one that only another input defines no longer compiles.
- A comptime function or variable of a shared header that uses a macro two inputs define differently is a compile error.
- A comptime library call or struct copy that runs past a `malloc`, `alloca` or VLA block, or uses a freed one, is a compile error.
- `once` test hooks run around each group of a suite that other tests split, and again when the next test needs different `flags`. Later groups used to run with nothing set up, and a `flags` change could crash or hang. See [docs/testing-hooks.md](docs/testing-hooks.md#once-hooks).
- `-fthread-safety` follows what orders two threads instead of asking whether a mutex is held. Data handed over by `thrd_create`, `thrd_join`, `call_once`, a condition variable or an atomic is no longer reported; threads holding different mutexes, a side that takes none, and a write after another thread's read now are. Reports name both lines and threads, once per pair of lines. See [docs/safety-threads.md](docs/safety-threads.md#what-orders-two-accesses).
- `-fthread-safety` also checks floating-point, complex and vector accesses, whole-struct copies, and what `memcpy`, `memset`, `strcpy` and similar calls touch.
- Reloading a header by name, in the debugger or with `:reload`, reloads every file that includes it.
- Comptime builtin calls are cheaper, so passes over large functions compile faster.

### Fixed

Atomics, threads and calls:

- Atomic stores, exchanges and compare-exchanges convert their value to the object's type. `atomic_store(&d, 7)` on an `_Atomic double` stored 0. An incompatible value is an error.
- `atomic_load` and `atomic_store` work on structs, unions and `_Float16`, and a native build makes them, and those on floating types, truly atomic.
- An atomic exchange or compare-exchange, or a struct assignment, inside a call argument no longer overwrites the other arguments.
- Comptime calls and block captures work inside the operands of an atomic compare-exchange.
- `-fthread-safety` counts a plain read, assignment or `++` of an `_Atomic` object as atomic, and the `<stdatomic.h>` macros no longer warn that a cast discards `_Atomic`.
- A test, a `@build` function or a `cc_call` that leaves threads running gets the value it returned; a running thread could replace it.
- Exit handlers, destructors and repeated `cc_call` runs keep to their own stack while other threads are running.
- A function pointer to `signal`, `raise`, `longjmp` or a `<dlfcn.h>` function calls the VM's own when libc is linked, and `longjmp` can be assigned to a `void (*)(jmp_buf, int)`.
- Under MemorySanitizer, memory a host function hands to a program or a callback is no longer reported as uninitialised.

C front end and native builds:

- File-scope and `static` initializers report the pointer and conversion diagnostics that block initializers do.
- Converting between a floating value and a pointer, or `nullptr` to an arithmetic type, is an error instead of compiling.
- A `static` `bool` initialized with a number or an address holds 0 or 1.
- A static initializer can name an array row, as in `int *p = m[1];`, and a native build keeps constant addresses such as `(int *)16` and `(long)&x`.
- `sizeof` or pointer arithmetic over a variable-length row in a parameter list no longer crashes the compiler.
- Two spellings of the same block pointer type are compatible.
- A block literal's parameters follow the rules for a function's: `^(int n, int p[][n])` compiles, a repeated name is an error, and an unnamed parameter no longer shifts the ones after it.
- A block that returns an array returns a pointer, and a block literal can be called where it is written: `^(int x) { return x; }(5)`.
- A comma before the closing `)` of a parameter list is an error.
- `dlopen` and `dlsym` take `const char *`.
- The compile time of a function with thousands of locals no longer grows with the square of their number, in native builds too.

Preprocessor and diagnostics:

- Preprocessor errors and warnings follow `#line` and name the right line for a `_Pragma` and a `:load`-ed file. `#line` works inside an `#if` or a `#pragma cccc` block.
- `_Pragma("cccc comptime begin")` and the `emit`, `shared` and `suite` forms are errors that ask for the directive.
- A `#pragma` whose handlers only another input has is an error instead of being ignored.
- A directive on the last line of a file with no newline, and an `#include` typed at the REPL, no longer warn about extra tokens.

Comptime code, attributes and passes:

- A header's comptime block can be included from two input files, with or without an include guard, whatever it declares.
- A comptime block accepts a prototype, a `struct` with an attribute, and a declaration that starts with `@name` or a `__comptime`-style keyword.
- A `const` comptime variable with an initializer compiles, and comptime code can call a function that has attributes after its parameter list.
- A function that comptime code calls prints its warnings once, and an attribute with a handler is not reported as unknown there.
- Custom attributes on arrays are kept through completion, redeclarations, typedefs and parameters, and handlers run for array types behind a pointer.
- An attribute argument in an anonymous struct or union member can name the members around it.
- A custom attribute on a return value runs its handler; one on a cast, a statement or an array type name is an error.
- A redeclaration that repeats a custom attribute's string argument is not a conflict, and one after a handler ran no longer makes a second object.
- With several input files, a pass looks names up in the file that registered it, not the last one.
- A pass can make a block read a local of an enclosing function, and can rewrite the initializer of a pointer to variable-length rows in a native build.

Reload, REPL and debugger:

- A reload applies edits to the declarations, `#define`s and headers that comptime code reads, expands the calls in other files again, and `--watch` notices headers that only comptime code includes.
- After a reload or `fix`, passes look names up as they did in the build, and a `static` added by a reload no longer shadows another file's.
- A reload in which a pass reports an error is refused, one of a file that registers a pass is accepted, and one of a file that includes `<stdlib.h>` no longer loops forever.
- The debugger's `fix` on a function of an earlier file is refused instead of reporting success.
- `:reload` accepts a file that defines no function, and `cccc repl --watch` notices saved headers from the start.
- `cccc repl` takes `--plugin`, `-l` and `-L`. A library that fails to load exits with status 1.
- The REPL reads a `#pragma cccc` block as one entry, and accepts a comptime block that holds only types or enums.
- A REPL entry that fails is refused whole: comptime code that does not compile, a comptime `static` it changed, and the value of an expression that faulted.
- At the REPL, a function defined after its prototype can be called from comptime code, and warnings still print after an error in an `#if`.

Test hooks:

- A failing `once` setup fails the test it was run for instead of crashing the harness, and an `exit_code` test runs the name-pattern `once` setups it matches.
- A `once` teardown runs once, when the tests leave its suite, whether or not the suite has a `once` setup. It is skipped if none of its tests ran.
- `once` hooks that name neither a `suite` nor a `name` run once for the whole run instead of being ignored.
- A `once` setup with only a `name` pattern keeps the globals it set when the suite of its first match ends.

## [0.38.2] - 2026-12-19

v0.38.0 and v0.38.1 were tagged but their release builds failed, so neither was published; this release carries their changes (see 0.38.1 and 0.38.0 below).

### Fixed

- Fixed: `tests/smoke/cc_driver.sh` waits a clock tick before it touches a header, so a filesystem with one-second timestamps does not make `make -q` miss the change.

## [0.38.1] - 2026-12-19

v0.38.0 was tagged but its release build failed, so it was never published; this release carries its changes (see 0.38.0 below).

### Fixed

- Fixed: the docs build (`doxygen Doxyfile`) passes; `building.h` no longer writes `@build` where Doxygen reads a command, and `__builtin_build_test_step` documents `ctx`.

- Fixed: smoke scripts build their helper libraries with `$CCCC_NATIVE_CC` when it is set, so `tests/smoke/ffi_scalar_abi.sh` passes on a host whose `cc` is a gcc without `_BitInt`.

## [0.38.0] - 2026-12-19

The lean rewrite lands: cccc is standard C23 plus comptime, split into a core (`src/core/`) and a comptime layer (`src/cccc/`), with the extension points (syntax macros, readers, operator, attribute and pragma definitions, the driver API) the removed features return on. The removals are listed under Removed below; run `cccc` as before, or `cccc run`/`cccc test`/`cccc build` for the subcommands.

### Changed

- `#include <cccc/reflection.h>` (and `<cccc/driver.h>`, `<cccc/comptime/*.h>`) works as a plain include; `#pragma cccc comptime include` still does. A comptime block in an included header keeps its text out of the runtime unit, so one header can hold runtime and comptime code. In a source file too, nothing in a `comptime` block reaches the runtime unit: types, prototypes, `static_assert`s and `#define`s stay on the comptime side, and a type both sides need goes in a `shared` block.

- Added: `--testing` works with `--watch`. `cccc run --testing --watch app.c` runs the suite on each save and reloads only if every test passes; a suite that fails at startup waits for a save; `cccc --testing --watch suite.c` runs the suite on each save.

- Added: `cccc compile` is a bare `cccc` by name, so `cccc compile --testing app.c` runs the tests and then builds `./a.out`.

- Added: the `command` key of a config (`compile`, `run` or `debug`) sets what a bare `cccc file.c` means; a project file's `command` needs a trust grant. A bare `--testing` and an explicit subcommand word override it, and `tools/cccc-cc` always compiles.

- Changed: a REPL expression or breakpoint condition that calls `atof`, `atol`, `atoll`, `fflush`, `fputc`, `fwrite`, `getenv`, `perror`, `putc` or `strnlen` gives its string literals and code back once it has run.

- Added: `tools/cccc-cc` takes a gcc/clang command line and runs `cccc` and the host compiler, so a Makefile builds with `CC=tools/cccc-cc` (`-c` per file, `-E`, `-MMD -MF -MT -MP`, link-only and mixed object links, `-W` names cccc does not know dropped). See `docs/cc-driver.md` and `examples/make`.

- Added: `--list-warnings` prints the `-W` names cccc accepts.

- Fixed: objects built by separate `cccc -c` runs link together when they use `<threads.h>`, `<uchar.h>` or `_BitInt` wider than 128 bits; the native shims no longer define the same symbols in each object.

- Fixed: `va_arg(ap, struct T)` and `va_arg(ap, union U)` read the argument's address from its slot and return the wrong data in the VM.

- Fixed: a native build under gcc no longer overruns the caller's stack when an initialised flexible-struct global larger than 16 bytes is passed by value.

- Fixed: `--emit=preprocessed` output that uses `<stdatomic.h>` compiles under both clang and gcc. The `atomic_*` macros cast each address to the unqualified pointee, and `atomic_fetch_*` no longer expands to `__c11_atomic_*`.

- Changed: `__typeof__` and `__typeof` are keywords, so `--emit=preprocessed` keeps them instead of printing a bare `typeof`, which strict `-std=c11` and `-std=c17` reject.

- Changed: a file includes the cccc headers it uses; nothing is injected. A comptime file starts with `#pragma cccc comptime include <cccc/reflection.h>`, a test file includes `<cccc/testing.h>` and a build file `<cccc/building.h>`. A plain `#include <cccc/reflection.h>` outside comptime is an error that names the pragma.

- Added: `<cccc/reflection.h>` is an umbrella over seven parts under `<cccc/comptime/>` (`handles`, `tokens`, `diag`, `types`, `ast`, `gen`, `macro`), each includable on its own. See `docs/macros-headers.md`.

- Added: `<cccc/...>` headers resolve from disk and otherwise from the binary, so a copied `cccc` works anywhere. A source file's macros never expand inside them.

- Added: a minimal core library for embedding (`make lib MINIMAL=1`, `core_lib_minimal`) that leaves out the serializer, VM safety detectors, the debugger engine and libbacktrace. `cc_new` returns NULL, with a message, for a flag the library was built without.

- Added: `cc_call` calls a compiled function by name from an embedding host, with integer, floating and stack arguments (`CcArgs`). The core builds as a static library (`core_lib`, `make lib`) without the `src/cccc` headers, and `examples/embed/` shows a host that compiles C, registers a function and calls into it.

- Added: embedding through `cccc.h` alone. `VirtualMachine` is opaque there; `cc_new`/`cc_free` make and free one, and `cc_compile_file`/`cc_compile_string` compile into it; a fatal compile error returns -1 instead of exiting the host. `cc_init`/`cc_destroy` still work on a VM the caller allocates when the internal headers are included.

- Changed: compiler and test-harness messages no longer end in an old tracker number (`(#1081 residual)`, `(#1033 v1)`, `internal error (#1283)`); the wording is otherwise the same.

- Changed: a comptime function that faults (a bad pointer, a failed bounds check) is reported at the line that faulted, with a note naming the call that ran it. A host signal in a native call, such as `abort()`, names the line that made the call.

- Changed: an error from a comptime builtin such as `RegisterMemberHook`, `MakeFuncCall` or `BlockAddStmt` points at the line of comptime code that called it, not at the call that started the comptime run.

- Fixed: the host compiler's `-std` probe is killed with its process group after 10 seconds and counts as rejected, so a hanging compiler no longer hangs the build.

- Changed: a `RegisterMemberHook` or `RegisterPass` error that concerns a registered function adds a note naming where that function is defined.

- Fixed: a URL `#include` or `#embed` inside an emit block is an error at the directive, not a failure at lowering with no location.

- Changed: the bundled headers hold the C23 surface. `<errno.h>` defines `EDOM`, `ERANGE` and `EILSEQ`, `<signal.h>` the six C signals (plus `SIGTRAP`, which enters the debugger), and `struct tm` has no `tm_gmtoff` or `tm_zone`. The `thrd_*` status codes are 0 to 4 in glibc's order, and no longer the host's `EBUSY`, `ETIMEDOUT` and `ENOMEM`.

- Changed: a native build, and the host compile of a `cccc build` target, leave a `-I` directory that holds cccc's own headers off the compiler's command line, so the host compiles against its own headers.

- Fixed: `fpos_t`, `BUFSIZ`, `FILENAME_MAX`, `FOPEN_MAX`, `L_tmpnam` and `TMP_MAX` take the host's sizes, so `fgetpos` on Linux and `tmpnam` on macOS stay inside the guest's object.

- Added: `struct lconv` has the C99 `int_*` members. `<stdint.h>` has the least and fast types, the `_WIDTH` macros and the `_C` macros that match `int64_t`. `<inttypes.h>` has every `PRI*` and `SCN*` macro, `imaxabs`, `imaxdiv`, `strtoimax` and `strtoumax`.

- Added: the C23 `<math.h>` functions `exp2m1`, `exp10m1`, `log2p1`, `log10p1`, `logp1`, `rsqrt`, `powr`, `pown`, `rootn` and `compoundn` (with `f` and `l` variants) and their `<tgmath.h>` macros.

- Added: `<inttypes.h>` has `wcstoimax` and `wcstoumax`, and `strtoimax`, `strtoumax` and both wide forms are bounds-checked on their `endptr` like `strtol`.

- Fixed: `wcstol`, `wcstoll`, `wcstoul`, `wcstoull`, `wcstoimax` and `wcstoumax` accept the C23 `0b` prefix for base 0 and 2, and a native build gives `strtoimax` and `strtoumax` the same `0b` handling as the VM.

- Fixed: a test's unjoined threads are stopped when the test returns, not only when it fails. A detached thread left running by a passing test no longer races the next test's recompile, and a detached thread frees its record before it releases the interpreter lock.

- Fixed: `mtx_init` with `mtx_recursive | mtx_timed` makes a recursive mutex, and `-fthread-safety` no longer reports a second lock of a recursive mutex as a double lock.

- Changed: `mtx_init` rejects a type other than `mtx_plain`, `mtx_timed`, or either one or-ed with `mtx_recursive`, and `mtx_timedlock` is `thrd_error` on a mutex made without `mtx_timed`. `mtx_init` and `cnd_init` work on a `mtx_t` or `cnd_t` that was never cleared.

- Fixed: `call_once` makes a thread that arrives while another runs the function wait for it, and `mtx_lock` returns `thrd_error`, not `EDEADLK`, when `-fthread-safety` stops a double lock.

- Fixed: `thrd_join` and `thrd_detach` return `thrd_error` for a thread already joined or detached, where they read freed memory. `thrd_detach` while the thread runs its `tss` destructors no longer frees it under them.

- Fixed: a signal handler's blocked-signal mask and nesting are per thread, so a thread switch inside a handler no longer ends another thread's handler or blocks its signal.
- Added: `--safety=dangling` reports a pointer to a block's local used after the block ends (`p = &x;` inside `{ }`, `*p` after it), including when the block is left with `break`, `continue`, `goto` or computed `goto *p`.

- Removed: `--safety=stack` no longer tracks local variable liveness or counts local reads and writes; it keeps the 75% stack-use warning (`stack-errors` makes it an error). Use `--safety=dangling` for use after scope.

- Changed: `--safety=dangling` finds the frame behind an interior pointer with a binary search, so its cost no longer grows with the number of stack ranges a program has tagged.

- Changed: `[[cccc::test]]` functions are left out of native, `-c`, `-S`, `--emit=lowered` and `--emit=expanded` output; only the `--testing --native` harness contains them. `--no-emit-tests` is removed.

- Changed: `--testing` (`-t`) runs the `[[cccc::test]]` functions, and there is no `test` subcommand. Next to `compile`, `run`, `debug` or `build` it is a gate: the suite runs first and the mode starts only if every test passes (`cccc compile --testing app.c`, `cccc build --testing build.c`); a bare `cccc --testing app.c` only runs the tests, and with `-o`, `-c`, `-S` or `--emit` it gates that output. `--native`, `--test=`, `--test-suite=`, `--list-tests`, `--fail-fast`, `--test-timeout=` and `--test-format=` need `--testing`.

- Changed: the output modes are one option, `--emit=KIND`: `preprocessed`, `expanded`, `tokens`, `ast`, `decls` and `lowered` replace `-E`, `-m`, `-p`, `-a`, `-J` and `--lowered` (and their long names). `--emit=lowered` writes `-o`, default `./a.gen.c`; the rest print to standard output. It belongs to a bare compile and cannot be combined with `-c` or `-S`.

- Changed: words after `--` on a bare compile, `--test-run` and `cccc test --native` go last on the host compiler's command line (`cccc app.c -o app -- -O2 -g -framework Cocoa`). `CcccExecutable` targets pass their `AddLdFlag`, `AddFramework` and object words the same way.

- Removed: `-O`/`--optimize` (and `__OPTIMIZE__` from the VM), `-g`/`--debug-info`, `-s`/`--strip`, `--link-arg`, `-x`, `-P` and `-C`; pass host flags after `--`.

- Changed: boolean switches are `-fNAME` flags: `-fms-extensions`, `-fno-comptime`, `-fno-stdlib`, `-fno-preprocess`, `-fasm-passthru`, `-fno-vm-heap`, `-fthread-safety`, `-ftrap-fp-divzero` and `-fno-ffi` replace `--no-comptime`, `--no-stdlib`, `-X`/`--no-preprocess`, `-A`/`--asm-passthru`, `-V`/`--no-vm-heap`, `-T`/`--thread-safety`, `--trap-fp-divzero` and `--disable-ffi`. `.cccc.toml` keeps the bare names (`thread-safety = true`), `UnitOption` and a test's `flags=` take the `-f` spelling.

- Changed: `cccc -h` lists the commands and the options of a bare compile, and `cccc run -h`, `test -h`, `debug -h`, `build -h` and `repl -h` list only the options that command takes. The URL options have a section of their own, and an option error prints a one-line hint instead of the whole help.

- Removed: `--build`, `-b` and the `--build-NAME` options. `cccc build FILE [targets] [options]` is the only way to run a build script; `--build-target=app --build-jobs=8` is `app -j8` after the file, and `.cccc.toml` no longer takes `build-*` keys.

- Changed: the words after the build file are the build's own. `cccc build build.c app lib -j8 -k --out-dir=out` names targets (bare words or `--target=`) and takes `-jN`, `-k`, `-n`, `-q`, `-v`, `--list`, `--profile=`, `--triple=`, `--cc=`, `--cache[=PATH]`, `--tool-allow=`, `--opt=K=V`, `--install` and `--` for `BuildArgv`; cccc's own options go before the file. An unknown build option is an error.

- Added: `TestStep(ctx, name, glob, flags)` and `TestStepWith(ctx, tool, name, glob, flags)` run `cccc --testing` on every file matching `glob` (plus the file's own `// CCCC_FLAGS:` line) under one target, so other targets can `DependsOn` the tests.

- Changed: the build entry. `cccc build` runs the file's `@build` factories (`[[cccc::build]]`; `@build("default")` marks the ones a bare build runs, and none marked is an error that lists them), and a file with no factories is a build script whose plain `int main(int argc, char **argv)` is the entry; it gets the build context from `BuildNew(argc, argv)`. `[[cccc::build_target]]` is now `[[cccc::build]]`; the entry-function meaning of `[[cccc::build]]`, the `build_main` name and `--build-entry` are removed. In a file with factories, `main` stays the program's and the build never calls it. See `docs/build-recipes.md`.

- Changed: the command line is a `cc` drop-in. A bare `cccc file.c` builds a native executable (`./a.out`, or `-o`), `-c` writes an object file, `-S` assembly and `--emit=lowered` lowered C. `cccc run`, `debug`, `build` and `repl` are subcommands that own their arguments; program arguments follow `--`. `-c=native`, `-c=generated`, `-c=object`, `-r`/`--repl` and `--run` are removed. VM-only options (`-0`..`-3`, `--safety=`, `-V`, `-T`, `--trap-fp-divzero`, `--vm-profile`, `-d`, `--watch`) are errors on a bare compile that name `cccc run`; the same options in `.cccc.toml` are skipped by a compile and apply under `run`, `debug` and `test`. `-S`, `-w` and `-std=` have their `cc` meanings; the old `-g`, `-s` and `-w` meanings are the long options `--debug`, `--no-stdlib` and `--Werror`. `--plugin=NAME` loads a comptime add-on into any compile or run (a path, or `NAME.c` in the `-I` directories) and `--plugin-opt=key=value` configures it; the add-on reads the value with `PluginOption(key)`. `UnitOption(u, word)` gives a driver `Unit` a command-line word such as `-2` or `--safety=bounds`. A `[commands]` table in `.cccc.toml` names project commands, so `cccc bench` runs a stored cccc command line; each command is a trust grant. See `docs/cli.md`.

- Added: VM safety checks. `-0` to `-3` pick a level and `--safety=LIST` adds or removes (`-name`) detectors: `overflow`, `format`, `stack-canaries`, `heap-canaries`, `leaks`, `bounds`, `uaf`, `types`, `uninit`, `poison`, `dangling`, `alignment`, `provenance`, `arith`, `stack`, `stack-errors`, `random-canaries`, `tagging` and `cfi`. `#pragma cccc config(...)` sets them from source, and a violation stops the debugger with the detector's name when a terminal is attached. The checks add nothing to a program run at `-0`.

- Added: `--test-run[=LEVEL]` runs the program under the VM's safety checks and builds natively only if it ran clean.

- Fixed: a program that cannot be lowered to C reports the error at its source location where it has one, through the usual diagnostics; a comptime `RunNative` returns a failure status instead of ending the compile.

- Changed: `RunNative` builds the program `UnitCompile` produced instead of compiling its sources again, so comptime code runs once, pass sources apply, and `#pragma cccc link` libraries are linked. `UnitNative(u)` compiles a unit for `RunNative` only, so it may use `_Decimal` and `_BitInt` wider than 128. `RunNative` takes `RunOptions` like `RunVM`: with options it builds in a forked child that writes its output to `stdout_path`/`stderr_path` and stops at `timeout_ms`.

- Changed: a comptime call in an expression, a case label or an initializer is a compile error when the function has a parameter that is not `Node *`; such a parameter used to receive the argument's node pointer. An attribute handler must take `AttrTarget *` and then `Node *` parameters, checked where it is defined, and a member hook only `Node *` parameters, checked by `RegisterMemberHook`.

- Added: comptime code can compile other programs and run them through `<cccc/driver.h>`: `Unit`/`Program` handles, `RunVM` in a VM of their own (in-process, or forked with `isolate`, a timeout and captured output), `RunNative` and `Spawn`.

- Changed: a URL that cannot be included because cccc was built without curl reports "URL includes and embeds require CCCC to be built with CCCC_HAS_CURL=1" for both `#include` and `#embed`.

- Changed: `cc_add_breakpoint`, `cc_remove_breakpoint` and `cc_add_watchpoint` no longer print; `cc_remove_breakpoint` returns 0, or -1 for an index with no breakpoint, and `cc_add_breakpoint` returns the existing breakpoint at a PC that has one.

- Changed: once a program has passed a callback to a library, each call into a `-l` or `dlsym` function costs about 12% less on macOS.

- Fixed: `test_leaks` no longer reports, on some runs, the lock that cccc keeps for threads still running when a program or compile-time call ends.

- Changed: calls into host functions skip looking the callee up in the compile-time builtin table on every call, so a loop of calls to a trivial library function runs about twice as fast.

- Fixed: a program whose library-thread callback, or one of its own threads, starts running without blocking while the program ends exits after the short wait instead of hanging.

- Added: when a host library's thread that called back into the program exits, the `tss_create` destructors of the values it set run, as they do for the program's own threads.

- Fixed: a program whose callback is blocked on a library thread when it ends, in a library call or on a lock the program held, exits after a short wait instead of hanging.

- Fixed: linking a library with `-l` no longer replaces cccc's own versions of standard functions with the ones the library depends on; on Linux a `-l` program using `thrd_create` crashed, and `thrd_yield` stopped letting other threads run.

- Fixed: `thrd_yield` lets a thread waiting for its turn run before the caller continues, instead of often taking the turn straight back.

- Added: a host library can call a callback from a thread of its own, such as a worker it starts and joins inside one call, or an event thread that fires later. The callback runs as a thread of the program with its own thread-local variables, and other threads run while the program waits in a call to the library.

- Documented: callbacks made for a host library are kept for the life of the process, so a library may hold one indefinitely.

- Added: `-Wignored-features` warns when a function converted to `void *` or another non-function type is passed to a `-l` library function, which receives a VM address it cannot call. Warnings raised while generating code are printed instead of dropped.

- Added: a callback the host hands back, as a function-pointer return or through memory it fills, is callable from the program, and a function-pointer return compares equal to the function the program passed.

- Added: a function from a `-l` library or `dlsym` can take one of the program's own functions as a callback, with any number of integer, pointer, `float` and `double` arguments and returns. A libc function passed as a callback reaches the host as its real address, and a callback the host calls after the program has ended stops the calling library thread, or, on the program's own thread, reports an error, instead of crashing.

- Changed: calls into host functions reuse the libffi call description prepared for the first call of the same shape, so a loop of host calls runs about 10% faster.

- Fixed: a file-scope call can generate the definition of a prototyped function that an earlier call's generated block named, instead of failing with "redefinition".

- Fixed: a block that a file-scope call generates can call a function the program defines, or one an earlier call generated behind a prototype, instead of failing with "undefined function".

- Fixed: a static initializer that takes the address of a thread-local, or of one's element or member, is refused as not a constant instead of pointing at the wrong memory, and a declaration of an object that disagrees with an earlier one about `thread_local` is an error.

- Fixed: a thread started by comptime code that is still asleep when cccc exits is given a moment to stop and, if it has not, exits when it wakes, instead of resuming on freed memory and leaking the mutexes the program never destroyed.

- Fixed: a debugger condition or `return <expr>` expands macros as the paused function's own file defines them, instead of the last file compiled, and a `reload` or `:reload` that changes a `#define` updates it instead of keeping the old definition.

- Added: syntax macros and pragma handlers apply in a REPL session, to every line after the one that defines them and to `:load`-ed files, and a debugger `reload` or `--watch` save replaces a file's handlers and expands its uses again, instead of failing with "undefined variable".

- Fixed: a `:load`-ed file whose declaration has its attributes on a line of their own loads, instead of failing with "expected a declaration", and its errors name the file's own lines instead of counting from each declaration.

- Fixed: a debugger breakpoint condition and the value of `return <expr>` expand `#define` macros, instead of failing with "failed to compile expression".

- Added: a debugger breakpoint condition and the value of `return <expr>` can call comptime functions, which run on top of the paused program when the expression compiles.

- Fixed: a comptime global or `static` whose initializer names a function with no definition refuses the REPL line, `--watch` save or debugger `reload` instead of ending the session, and the error points at the global's declaration.

- Fixed: a comptime function or variable refused by the REPL, `--watch` or debugger `reload` gives back the code it generated, instead of leaving it above the live program.

- Fixed: comptime code that calls, or takes the address of, a function with no definition refuses the REPL line, `--watch` save or debugger `reload` instead of ending the session, and the error points at the function's declaration.

- Fixed: REPL comptime code can name a global typed in the session, reading a copy made from its initializer as a build does, instead of failing with "undefined variable".

- Fixed: REPL comptime code can call a function typed in the session, which it gets a copy of when the comptime program is built, instead of failing with "undefined function in macro bytecode".

- Fixed: a program thread that runs while a `--watch` or debugger `reload`'s comptime code waits on a thread or lock runs as program code, instead of under the comptime capability classes and aborting with "return through a corrupted frame".

- Changed: a comptime call's threads end when it returns, detached ones included, as returning from `main` ends a program's threads, so a comptime thread that never finishes no longer runs on beside the compiler.

- Fixed: a compile error or fault in a thread started by comptime code fails the comptime call with that error, instead of hanging the build or going unreported.

- Fixed: a `--watch` or debugger `reload` accepts comptime code that names a runtime global of the file, as a build does, whether the reload adds the global or the program already had it.

- Fixed: comptime code run with `--comptime-allow=thread` can start, join and exit threads instead of aborting with "return through a corrupted frame" or hanging the program. Each comptime thread has its own copy of the comptime thread-locals.

- Fixed: under `-g`, the debugger's `restart` and `return` find a frame's entry snapshot when other threads have called functions since the frame was entered.

- Fixed: comptime code can read and write a `_Thread_local` variable. Comptime code has its own copy, apart from the program's, and it keeps its value between comptime calls and across a `--watch` or debugger `reload`.

- Fixed: a `CopyNode` refused during a `--watch` or debugger `reload` frees its work tables instead of leaking them on every refused reload.

- Fixed: a reload refused because a custom attribute handler rejected a member or parameter no longer stops later reloads from running attribute handlers, and a refused struct leaves no member attribute queued for the next declaration.

- Fixed: after a reload or REPL line is refused for an error in a parameter list, later reloads keep honouring `[[gnu::weak]]` and `__attribute__((weak))` on declarations.

- Fixed: reloading a changed function keeps the value of its `static _Thread_local` variables instead of resetting them and taking new thread-local storage each time.

- Fixed: a reload that defines a variable the file declared `extern` stores the definition's initializer in the declaration's storage, so functions the reload leaves unchanged see it. A definition of another type is refused.

- Fixed: comptime code can name a global declared with a trailing `__attribute__`, `[[...]]` attribute or asm label (`int x __attribute__((aligned(16)));`).

- Fixed: naming a global whose initializer takes a `static` function's address (`int (*fp)(int) = tw;`) from comptime code no longer stops the build with `unsupported relocation to undefined function`.

- Added: `alignas` and `alignof` are C23 keywords, spelled as `_Alignas` and `_Alignof` without `<stdalign.h>`. Below C23 they are ordinary identifiers.

- Fixed: under `-c=native`, a block inside a nested function that is inside another nested function and a block can capture a variable (including a `__block` one) of an outer function, as in the VM. It was an undeclared identifier.

- Fixed: under `-c=native`, two inputs may include different headers that define a `static` object or function of the same name. The later header's definition is renamed instead of failing as a redefinition.

- Fixed: under `-c=native`, each input has its own copy of a `static` object defined in a shared header, as in the VM, instead of one object shared by every input. A header `static` function that uses one, or has a `static` local, is copied per input too.

- Fixed: in the VM, a nested function reads and writes its parent's by-value struct, union or `_Complex` parameter and its `__block` variables instead of reading garbage or crashing. A block literal captures a `_Complex` parameter, and a `__block` variable reached through a block, a nested function and another block, the same way.

- Fixed: `constexpr auto n = 4;` at file scope is a constant (`int a[n];` is a valid array), and `const auto` and `constexpr auto` objects, at file and block scope, keep their `const`, so assigning to one is an error.

- Fixed: under `-c=native`, an array of `jmp_buf`, a pointer to one, or a cast to `jmp_buf *` compiles. It is spelled as `long long[40]`, so its size is the same 320 bytes as in the VM.

- Fixed: under `-c=native` on Linux, `setpayloadl`, `setpayloadsigl`, `getpayloadl`, `totalorderl`, `totalordermagl` and `canonicalizel` work on the host's `long double` (binary128 on aarch64, x87 on x86_64) instead of reading it as a `double`. A failed `setpayloadl` stores zero, and `setpayloadsigl` makes a signaling NaN.

- Fixed: a cccc built with gcc no longer segfaults at startup on Linux aarch64. `VirtualMachine` is about 20 KB instead of 500 KB because `--vm-profile` counts live on the heap, and the build warns about stack frames over 128 KB.

- Fixed: every declarator of a declaration may initialize a const object. `const int a = 1, b = 2;` and `struct S s = {1}, t = {2};` (with a const member) were rejected as assignments to a const variable at the second declarator.

- Fixed: assigning a whole struct or union that has a const member, at any depth (`t = s;` with `struct S { const int a; }`, a const array member, `*p = s`), is an error, as in gcc and clang. Initializing one (`struct S t = s;`) and a pointer-to-const member are unaffected.

- Fixed: the VM's `printf` family prints `inf` and `nan` (`INF` and `NAN` for `%F`, `%E`, `%G` and `%A`) as C requires, instead of `Inf` and `NaN`. A precision no longer cuts them short (`%.1g` of infinity was `I`), the `0` flag no longer pads them, and `%a` of infinity or NaN prints `inf`/`nan` instead of `0x1.000000p+1024`. `%a` without a precision prints the exact value (`0.1` is `0x1.999999999999ap-4`, `1.0` is `0x1p+0`) and `%A` starts with `0X`.

- Fixed: `-c=native` initializes a struct with a const member (`struct S s = {1, 2};`, `&(struct S){1, 2}`, a const bit-field, a const array member, a union) instead of failing in the host compiler. The struct definition in the output leaves member `const` off, as it already does for a local's own `const`.

- Fixed: `c ? p : q` with compatible but different pointer arms has the composite type, as in gcc and clang: `int (*)[]` against `int (*)[3]` is `int (*)[3]` (so `sizeof *(c ? p : q)` is `12`), a VLA beats an unknown size, a prototype beats `()`, and function return and parameter types merge.

- Fixed: a block-scope compound literal keeps its qualifiers. `&(const int){5}` is `const int *`, `&(_Atomic int){0}` is `_Atomic int *`, and a `const` literal accepts its own initializer. `atomic_exchange(&(_Atomic int){0}, 1)` and the other `atomic_*` calls on a compound literal compile under `-c=native`.

- Fixed: `-c=native` evaluates the operands of `__atomic_*` builtins (a store's value before its address), the arguments of a block call and an array member of a returned struct (`take(f().a, g())`) in the VM's order under any host compiler. A local whose address is never taken, and that no other operand writes, is no longer copied to a temporary, and `-m` output for a long operator chain around a call is produced in linear time.

- Fixed: `-c=native` output behaves as the VM where C leaves behaviour undefined. The host compile gets `-fwrapv` and `-fno-strict-aliasing`; a shift by a count outside the operand's width shifts 64 bits by `count & 63` and narrows (`1 << 33` is `0` for an `int`); integer `/` and `%` by zero stop with `DIVISION BY ZERO` (exit 255) and `INT_MIN / -1` wraps, on aarch64 and x86_64 alike. Pass `-fwrapv -fno-strict-aliasing` when compiling `-m` output by hand. In the VM, a signed `int` division narrows its result (`INT_MIN / -1 == INT_MIN` compares equal) and `LLONG_MIN % -1` is `0` on every host.

- Fixed: `_Generic` rejects two `long` (or two `long long`) associations as compatible types, as gcc and clang do; `long:` next to `long long:` stays valid.

- Fixed: `signed char` is a type of its own, distinct from plain `char` as in gcc and clang: `_Generic((char)0, char: 1, signed char: 2, unsigned char: 3)` selects `1`, `__builtin_types_compatible_p(char, signed char)` is `0`, `int8_t` selects the `signed char` arm, and `signed char *p = char_ptr;` warns with `-Wpointer-sign`.

- Fixed: a `constexpr` struct or union initialized from another constexpr value (`constexpr struct W w = {.p = q};`, `constexpr struct P r = q;`) reads its members from that value in constant expressions, and a global or static initializer may copy one (`struct W s = {.p = q};`) at file scope and in a function. A designator after the whole value still overrides its own member.

- Fixed: the pointer-mismatch checks apply to an array or function that converts to a pointer, so `int *p = long_array;`, `take(const_int_array)` and `char *a[2]` to `const char **` are diagnosed as in gcc and clang. A string literal still converts to `char *` without a warning.

- Fixed: the VM places an object declared `aligned(N)` or `_Alignas(N)` at `N` up to a page (4096 bytes), where it used to place anything above 64 at 64: globals, thread-locals, locals and a by-value parameter's copy (`&x % 128` was `64` for an `aligned(128)` parameter).

- Changed: a pointer conversion that discards a qualifier one level down or changes `_Atomic` is an `-Wincompatible-pointer-types` error, as in gcc: `char **` to `const char **` (and back), `_Atomic int *` to `int *`, and a function pointer whose parameters differ in a qualifier (`void (*)(const int *)` to `void (*)(int *)`). `-Wdiscarded-qualifiers` is on by default and sees through an array pointee (`const int (*)[3]` to `int (*)[3]`).

- Added: `-Wcompare-distinct-pointer-types`, on by default and in `-Wall`, warns on `==`, `!=` and the ordered comparisons between pointers to unrelated types (not `void *`).

- Fixed: the docs describe unnamed bit-field layout as the platform ABI (Linux aarch64 contributes, macOS arm64 and x86_64 match clang), the `_Alignof(x + g)` case of two `aligned` variants of one type, the `auto` declarations clang accepts, and the layout-guard failure of `-c=native` with gcc on macOS.

- Fixed: `-Wimplicit-int` no longer fires on a parameter an identifier list names and a declaration list types (`int f(a) char a; {...}`); an unlisted one (`int f(a, b) char a; {...}`) warns at its name. A prototype followed by a K&R definition no longer warns `-Wredundant-decls`, a second K&R definition of the same function is a redefinition error, and `-Wold-style-definition` points at the definition. `int g(a);`, an identifier list with no body, is an error, as in gcc and clang.

- Fixed: `__builtin_object_size` on a member of a `malloc`'d struct (`f->d`, `&f->d[3]`, `&f->n`) resolves to the allocation size minus the member's offset, as gcc and clang do, instead of `(size_t)-1`. A flexible array member of `malloc(sizeof *f + 20)` reports `20`; a subobject query on a non-trailing member is still bounded by the member.

- Changed: `-Wattributes` is on by default, as in gcc and clang, so an ignored attribute is reported without a flag: `cleanup` on a `static` or `extern` declaration, an unfit `transparent_union`, `aligned` or `packed` after a closing brace, and an unknown unscoped attribute. `-Wno-attributes` silences it. `[[gnu::aligned]]` after a function declarator's suffix (`int (*fp)(void) [[gnu::aligned(16)]];`) and `cleanup` on an `extern` declaration now warn too.

- Fixed: inside an enum body an enumerator has the type C23 gives it: `int` when the value fits, else the initializer's type (`A = 0xffffffffu` is `unsigned int`), and an enumerator without an initializer takes the previous one's type, widened when it overflows (`{A = 0xffffffffu, B}` makes `B` an `unsigned long`). They were `long` for any value above `INT_MAX`, which changed `sizeof` and `_Generic` in the body and in `-c=native` output.

- Fixed: `enum E : int;` followed by `enum E { A };` is an error, as in gcc and clang; the definition must repeat the underlying type.

- Changed: libffi is built from a copy in the source tree, so building cccc needs only a C compiler: no `libffi-dev`, Homebrew or `pkg-config`. The REPL has built-in line editing and history on a terminal (linenoise) instead of the optional GNU readline, and `make` no longer looks for readline. `Ctrl-C` at the prompt still raises SIGINT; `Ctrl-D` on an empty line exits.

- Fixed: `#pragma STDC FP_CONTRACT`, `FENV_ACCESS` and `CX_LIMITED_RANGE`, and the loop hints `GCC unroll`, `clang loop`, `unroll` and `nounroll`, keep their place in `-m` and `-c=native` output (as `_Pragma`) instead of being hoisted to the top, out of their function. A loop hint at file scope and a bad `STDC` value are errors. `#pragma clang assume_nonnull` is dropped.

- Fixed: `#pragma GCC optimize`, `target`, `push_options`, `pop_options` and `reset_options` apply to the functions defined in their region in `-m` and `-c=native` output, as attributes, instead of being replayed at the top where they did nothing. `__attribute__((optimize(...)))` is carried into that output too (through a guard, so clang hosts do not warn). `#pragma clang attribute` is an error in a user file.

- Fixed: a comptime call inside a static array, struct or union initializer (`static int a[2] = {f(), 1};`), global or `static` local, expands like one in a scalar initializer. Before, it was rejected as "not a compile-time constant", and a comptime function returning a value got that message instead of the one about returning `Node*`.

- Fixed: code generated by a file-scope comptime call sees the `[[cccc::operator]]` definitions written above the call (`Quote("20 <+> 22")`), and calling an operator's function from generated code no longer reports `operator "<+>" is already defined`. An operator on a comptime function (`[[cccc::comptime(operator(...))]]`) is seen too, and generated code can call a comptime function directly (`Quote("{ return join(20, 22); }")`); that call was reported as `undefined function`.

- Fixed: a diagnostic on a source line over 256 bytes shows a window of the line around the error, with `...` where text is cut, and keeps its caret and message. Before, a line over 4 KB printed only the truncated line and `1 error generated.`; the caret was also misplaced past column 1024.

- Fixed: a declarator or abstract declarator nested in parentheses parses in time proportional to its depth. It used to double at each level (`int ((((((((((((((((((((((x))))))))))))))))))))));` took seconds).

- Fixed: a braced value under a range designator (`[0 ... 3] = {...}`) parses in linear time in its expressions instead of quadratic.

- Fixed: `free` returns a block to the VM heap, so a `malloc`/`free` loop no longer runs out of memory (`malloc(64)` used to return `NULL` after about 600 000 iterations). Adjacent free blocks merge and a block splits to fit a smaller request. The allocator's records are outside the heap, so a write through a freed or overrun pointer cannot corrupt it. A `free` of a pointer that does not start a block is reported like a double free. `alloca` and VLA storage is freed at block or frame exit in every program, including ones that use `__builtin_dynamic_object_size` or threads.

- Fixed: deeply nested input no longer crashes the compiler. Parentheses, `else if` chains, blocks, declarators, initializers and `#if` expressions nest tens of thousands of levels deep (a 4000-deep parenthesis used to segfault), and nesting beyond that is the error `nesting too deep`.

- Fixed: a `--test-timeout` stops the test between two VM instructions instead of at an arbitrary point, so a timeout inside `malloc`, `stdio` or an FFI call no longer leaves a host lock held or a structure half written. A test blocked in a host call that never returns is still stopped, 200 ms after the timeout.

- Fixed: `#pragma GCC visibility push(kind)` / `pop` scope the declarations between them in `-m` and `-c=native` output. Each external declaration prints `__attribute__((visibility("kind")))` instead of the pragmas being replayed together at the top. Other unknown pragmas are still replayed there.

- Fixed: `--build-target` can be given more than once, and every named target is built (`--build-target=a --build-target=b`). Before, the last one replaced the rest. A name that matches no target fails the run before anything is built, and factory names cannot be mixed with other target names.

- Fixed: unary `+`, `~` and a shift on an `aligned` enum typedef give the enum's integer type with its natural alignment (`__alignof__(+a)`), as in gcc and clang.

- Fixed: a `vector_size` vector is copied whole, in an initializer and an assignment (`xmm b = a;`, `b = a;`, `{a, b}` in an array or struct), as in gcc and clang. A vector of another type, or a scalar, is an error, and a diagnostic names a vector as `__vector(4) float`.

- Fixed: `aligned(N)` on a struct, union or enum typedef lowers the alignment as well as raising it, and `-c=native` keeps it for a tagged type (`typedef struct T T4 __attribute__((aligned(4)))` no longer fails the layout check). `aligned` on a typedef of a type with no body yet is an error, since gcc and clang disagree on it.

- Fixed: `aligned(N)` on a variable lowers the alignment as well as raising it, like gcc and clang (`long long w __attribute__((aligned(2)))` has alignment 2), and a later declaration without it leaves the request alone. `-c=native` keeps it on every declaration. A function-local `static` variable's `aligned(N)` now places it at that alignment.

- Added: `-c=native`, `-m` and `-c=generated` accept a `vector_size` type outside a system header, and print it as `elem __attribute__((vector_size(N)))`. A vector converted to a pointer, dereferenced or used as an index is an error, as in gcc and clang.

- Fixed: `aligned(N)` on a typedef lowers the alignment as well as raising it, like gcc and clang (`typedef long long ll __attribute__((aligned(4)))` has alignment 4). `-c=native` keeps it on the typedef, and an `aligned(N)` on a vector member no longer lowers it.

- Added: `roundeven`, `nextup`, `nextdown` and the narrowing functions `fadd`, `fsub`, `fmul`, `fdiv`, `ffma`, `fsqrt` (`fadd`, `faddl`) and `dadd`, `dsub`, `dmul`, `ddiv`, `dfma`, `dsqrt` (`daddl`) to `<math.h>`. The narrowing functions round the exact result once.

- Fixed: the C23 functions of `<tgmath.h>` (`roundeven`, `nextup`, `nextdown`, `exp10`, the `*pi` functions, the `fmaximum` and `fromfp` families, `llogb`, and the narrowing `fadd` and `dadd` families) are type-generic.

- Fixed: a `float` signaling NaN keeps its pattern through loads, stores, copies and calls in the VM, and `__builtin_nans`, `__builtin_nansf` and `__builtin_nansl` are signaling under `-c=native`. A `(float)` or `(double)` conversion quiets it, as C requires.

- Added: `__builtin_issignaling`, `__builtin_iseqsig` and `__builtin_tgmath`.

- Fixed: `issignaling`, `iseqsig` and the `<tgmath.h>` macros take a comptime call without a cast.

- Fixed: every C99/C11 macro of `<tgmath.h>` is type-generic (`cbrt` of a `float` is a `float`), and an integer argument counts as `double` (`pow(int, float)` is a `double`).

- Fixed: `iseqsig` compares in the wider type of its two arguments, and raises `FE_INVALID` for a quiet NaN too.

- Fixed: a character constant such as `'\377'` is signed on aarch64 Linux, like every other `char`.

- Fixed: the classification macros and builtins (`isnan` and relatives) work under `--disable-ffi`, `--ffi-allow` and `--ffi-deny`.

- Added: `__builtin_isnormal` and `__builtin_fpclassify`.

- Fixed: `isnan`, `isinf`, `isfinite`, `isnormal`, `signbit` and `fpclassify` take a comptime call without a cast.

- Fixed: `__builtin_isnan`, `__builtin_isinf` and `__builtin_isfinite` evaluate their argument once, and `__builtin_signbit` is set for `-0.0` and negative NaN.

- Changed: `__builtin_isnan` and its relatives reject an integer argument, as gcc and clang do; the `<math.h>` macros still take one.

- Fixed: under `-c=native`, classifying a `long double` outside the range of `double` is right on Linux.

- Fixed: assigning, initializing, returning, casting or passing a comptime call is checked after the call expands, so an incompatible type is a compile error instead of a garbage value, and `-Wconversion`, `-Wformat` and `-Wfloat-equal` apply to it.

- Fixed: in a REPL session and `:reload`, comptime code that runs while a line is parsed (an array size, an enumerator, an attribute handler, a member hook) works instead of being refused.

- Fixed: an expression holding a comptime call takes the type of what the call returns, instead of converting it as `long`: `half() + 1` is `3.5`, pointer arithmetic, `[]`, `.` and `->` work on a call, and a `float` result is promoted through `...`.

- Changed: a comptime call where the type is needed while parsing (`sizeof`, `typeof`, `auto`, `_Generic`, `switch` and the like) is a compile error that asks for a cast.

- Added: a REPL session defines and calls `[[cccc::comptime]]` functions and variables, typed at the prompt, `:load`-ed or `#include`d.

- Changed: `:reload` adds comptime code to a program that had none, instead of refusing.

- Added: `--prelude` and `--prelude-std` include a header ahead of every input file, not only a REPL session, and `-include <header>` is another spelling of `--prelude`.

- Changed: the long form of `-I` is `--include-path`; `--include` is an error.

- Fixed: in the VM, a variable-length array declaration reached again by `goto`, `switch` or `longjmp` frees the earlier array, instead of running out of memory.

- Changed: the error for a `static` function declaration after a non-static one names the function.

- Fixed: a `cleanup` variable declared directly after a label, `case` or `default` runs its handler. Under `-c=native`, `-m` and `-c=generated`, a `cleanup` variable or variable-length array declared there stays in scope to the end of its block.

- Fixed: a label followed by a declaration as the body of an `if`, `switch` or loop is a compile error.

- Fixed: a file-scope variable declared both with and without `static` is a compile error (`extern` after `static` stays valid).

- Fixed: `typedef` and `extern` declarations work directly after a label or `case`, instead of failing to parse or declaring a local.

- Fixed: a name given two meanings in one scope is a compile error, as are a repeated local or parameter name and a block-scope declaration that contradicts the file's object or function of that name. A REPL session may redo a file-scope declaration.

- Fixed: `register` and `_Thread_local` on a function are compile errors.

- Fixed: one declaration may name both functions and objects in either order (`int f(void), v;`, `int v, f(void);`), including in a `for` initialiser or after a label. A function declarator after an object used to become a variable that failed when called.

- Fixed: a block-scope `static` function declaration is a compile error, instead of failing with `undefined function` at the call.

- Fixed: `aligned(N)` on a function aligns its address in the VM (up to 64 bytes), as `-c=native` does.

- Fixed: initialising a function declarator (`F p = f;`, `typeof(f) q = f;`, `int x, g(int) = f;`) is a compile error naming the function, instead of a misleading error or a silently built function-typed variable.

- Fixed: `aligned(N)` on a function raises what `__alignof__` of it gives, and is kept in `-c=native`, `-m` and `-c=generated` output.

- Fixed: `typeof` of a function name is the function type, not a pointer to it, so `typeof(f) *p = f;` compiles and `typeof(f) g;` declares a function.

- Fixed: a REPL line may mix declarations and expressions (`int v; v = 42; v`), instead of reading everything after a first declaration as more declarations. Only the last expression's value prints.

- Added: a file-scope array that is never given a size (`int a[];`) has one element and warns under `-Wtentative-definition-array`, on by default.

- Fixed: `sizeof` of a function is 1 and `_Alignof` of one is the platform's function alignment, instead of the pointer's. Both warn under `-Wpointer-arith`.

- Added: a declaration that declares nothing (`int;`, `typedef int;`, `static struct S { ... };`) warns under `-Wmissing-declarations`, on by default.

- Added: `__builtin_offsetof`, which `offsetof` uses. A bit-field is an error, and a constant subscript folds in `_Static_assert` and array lengths.

- Fixed: a global whose struct or union type is never completed is an error.

- Fixed: `sizeof`, `_Alignof`, pointer arithmetic, compound literals, values and function definitions that need a complete type reject an incomplete one.

- Fixed: `offsetof` of an unknown member, or on an incomplete struct, is an error instead of a crash.

- Fixed: an array of incomplete, `void` or function type is an error.

- Changed: a tagged or typedef-name struct or union with no member name no longer adds a member; it warns under `-Wmissing-declarations`. `-fms-extensions` makes it a member.

- Fixed: a struct or union member of incomplete type, `void` or function type is an error, as is a flexible array member that is not last in a struct. A bare `struct tag;` member of an incomplete tag adds no member and warns.

- Fixed: `_Static_assert` may omit its message, as `static_assert` may. Before C23 both are accepted and warn under `-Wpedantic`.

- Fixed: `static_assert` inside a `#pragma cccc comptime` block compiles, and is checked with the runtime code.

- Fixed: a comptime or test declaration may start with `typeof(...)`, `_Atomic(...)` or `_BitInt(N)`, and a comptime function may return a function pointer.

- Fixed: a comptime or test function may define its struct, union or enum return type inline.

- Fixed: `[[cccc::comptime]]` before a statement is an error, instead of dropping it.

- Fixed: `[[cccc::comptime]]` before a block or punctuation is an error, instead of taking the declarations or statements after it.

- Fixed: a multi-character constant takes every character (`'ab'` is `0x6162`), a non-ASCII character in a plain constant counts as its UTF-8 bytes, and a constant past four bytes warns under `-Wmultichar`. More than one character in a `u8`, `u`, `U` or `L` constant is an error.

- Fixed: warnings are not reported inside cccc's own headers, and `-Wpedantic` is silent for what their macros expand to.

- Fixed: a plain character constant, also in `#if`, and a stringized argument accept bytes that are not valid UTF-8.

- Fixed: invalid UTF-8 in a `u8"..."` literal, or in a string joined to one, is an error, and `u8"a" u"b"` is rejected.

- Fixed: before C99, the `-Wpedantic` warning for `//` comments appears once per file and not for comments in a skipped `#if` block or one of cccc's own headers. A `<...>` header of your own warns.

- Fixed: invalid UTF-8 and stray characters are accepted in a skipped `#if` block or an unused `#define`.

- Fixed: `-Wmultichar` is silent for constants that are never compiled, and `#pragma GCC diagnostic ignored` suppresses it.

- Fixed: before C23, a `u8'x'` at the start of a line no longer joins the line above it.

- Fixed: `_Pragma("")` no longer crashes.

- Fixed: `-X`/`--no-preprocess` compiles programs with keywords, numbers and adjacent string literals.

- Fixed: a `\x` escape with no digits is accepted in a skipped `#if` block, an unused `#define` or a stringized argument.

- Fixed: an unmatched `'` or `"` in a skipped `#if` block or an unused `#define` is accepted, and `#error`/`#warning` text may hold an apostrophe. A character literal no longer searches past the end of its line for the closing quote.

- Fixed: `cccc -r` applies `-W` and `-Werror`, and refuses `--max-errors`, which it has no use for.

- Fixed: an unknown short option is reported as unknown, instead of as missing its argument, and a missing or unwanted argument names the option as typed.

- The REPL runs the preprocessor, so `#include`, `#define` and `#if` work at the prompt and in `:load`-ed files, and `-I`, `-D` and `-U` apply. New `--prelude` and `--prelude-std` options include headers before the first prompt.

- Fixed: `cccc -r` registers the standard library, so it can call C library functions; `-S` turns that off.

- Fixed: a REPL session can run threads across lines, instead of crashing the host on the next line or on `thrd_join`. Ending the session stops the threads still running.

- Fixed: the REPL and the debugger's `fix` refuse a variable redeclared with a conflicting type, instead of keeping its old storage under the new type and crashing.

- Fixed: after a `--watch` or debugger `reload` added a function or variable, reloading an unrelated file could accept it as part of the program.

- Fixed: a REPL variable declared `extern` or without an initializer takes the initializer of a later definition, and a refused declaration leaves its names free to declare again.

- Fixed: a REPL or `:load` line can complete the type of an earlier incomplete variable (an array size or a struct), up to 1 MiB, instead of overwriting other variables. The variable keeps its address.

- Fixed: a REPL session reads and writes `_Thread_local` variables instead of crashing, and a `reload` that adds one to a running program no longer writes past its thread-local storage. Adding one while another thread is running is refused.

- Fixed: a `PublishNode` that conflicts with an earlier declaration during a `--watch` or debugger `reload` refuses the reload, instead of ending the program.

- Fixed: a `--watch` or debugger `reload` runs file-scope calls outside any function, as a build does, and a call that quotes a function definition no longer fails a later reload with `redefinition of`.

- Fixed: a refused REPL declaration, `:load` or debugger `fix` gives back the code and data it emitted, and a prototype it had defined is only a prototype again, so calling it reports an undefined function instead of hanging.

- Fixed: a `--watch` or debugger `reload` that changes a comptime function or variable refuses a file-scope call that names another input's `static`, as a build does, instead of binding it.

- Fixed: a function built from a file-scope call gets exactly the locals its body uses. A body quoted before `WithFn` no longer crashes the program, and quoting two bodies before `FnSetBody` no longer gives one function the other's locals (an undeclared identifier under `-c=native`).

- Fixed: a `--watch` or debugger `reload` that changes a comptime function or variable passes file-scope calls their arguments, instead of refusing the reload over garbage pointers.

- Fixed: a `--watch` or debugger `reload`, or a REPL line, that uses a function or global that is never defined is refused with an error at the use, instead of ending the process.

- Fixed: `--watch` and the debugger `reload` accept a file whose file-scope call names a runtime global or function, `static` and `constexpr` ones and those added by the same edit included.

- Fixed: an error from a comptime builtin during a `--watch` or debugger `reload` is reported and the program keeps running, instead of ending it with a comptime memory fault.

- Fixed: code built by a file-scope call, reader or syntax macro can name a `static` or `constexpr` global of its own input file, including a `constexpr` one in constant expressions.

- Fixed: comptime code can call, or take the address of, a runtime function whose body uses a syntax macro or reader once that body is expanded; a call made earlier reports `'f' is called before its body is expanded` instead of failing the build.

- Fixed: functions from a `-l` library or `dlsym` take and return `float`, `_Float16`, `long double`, `float _Complex`, `double _Complex`, `__int128` and `_BitInt(65..128)` as the host ABI expects, including `__int128` arguments on Linux aarch64. `long double _Complex` values and a 128-bit integer through `...` are rejected instead of reaching the host as addresses.

- Fixed: positional initializers skip unnamed bit-fields, so `struct { int : 3; int x; } s = {1};` sets `x`; this also holds for a union's first member and for `$@k` initializer splices.

- Fixed: C23 empty braces initialize a union (`union { int a; char buf[64]; } u = {};`) and a scalar (`int a = {};`, `int *p[1] = {[0] = {}};`).

- Fixed: zero initializers of host-owned types (`fenv_t`, `mbstate_t`, `max_align_t`) compile under `-c=native` as arrays, union members, compound literals and statics; a non-zero initializer of one is reported by cccc.

- Fixed: `-c=native` output steps pointer arithmetic and global initializers over host-sized types (`max_align_t`, `mbstate_t`, `fpos_t`) by the host's `sizeof`, so arrays of them index correctly under gcc on macOS and with glibc.

- Fixed: the build accepts gcc 13, which only knows `-std=c2x`.

- Fixed: a by-value parameter aligned above 16 bytes is aligned in `-c=native` output under gcc, which copied the argument to only a 16-byte boundary.

- Fixed: ccccl reports a form with the wrong number of operands, or a malformed `let`, `cond`, `lambda`, `label` or `define`, at the form instead of faulting; a parameter or `label` name must be a symbol, not `nil`, `t` or a dotted tail.

- Fixed: an error in a comptime function body no longer carries a bogus `expanded from macro` note.

- Fixed: `?:` with a null pointer constant arm (`0`, `NULL`, `(void *)0`, `nullptr`) has the other arm's type, so `(c ? p : NULL)[0]` compiles, and pointer arms keep both pointees' qualifiers.

- Fixed: member access on a struct or union value from `?:`, a cast, an assignment or a statement expression, such as `(c ? a : b).x`.

- Changed: `?:` arms pointing to incompatible types have type `void *` and are an error under `-Wincompatible-pointer-types`; arms differing only in signedness warn under `-Wpointer-sign`.

- Fixed: compile time is linear in the length of an operator chain; 20,000 terms took 36 seconds and now take 0.1.

- Fixed: unary `~`, `-` and shifts on a bit-field wider than 32 bits compute in its declared type in `-c=native` output under gcc, as in the VM.

- Fixed: a bit-field narrower than 32 bits promotes to `int`, and a 32-bit one to `int` or `unsigned int`, whatever its declared type, so `s.small - 8` is negative for `unsigned small : 3`.

- Fixed: `-m`, `-c=native` and `-c=generated` no longer crash on an expression with thousands of operators.

- Fixed: `-c=native`, `-m` and `-c=generated` output evaluates operands in the VM's order under every host compiler: callee then arguments and binary operands left to right, and the value of `=` before its target.

- Changed: `-c=native` and `-c=object` pass `-ffp-contract=off` to the host compiler, so `a*b+c` is never fused and floating-point results match the VM.

- Changed: an implicit conversion between incompatible pointer types is an error by default; `-Wno-error=incompatible-pointer-types` makes it a warning. Targets differing only in signedness warn under the new `-Wpointer-sign`.

- Fixed: `&function` has the function pointer type, and `int (*)()` is compatible with a prototyped function pointer.

- Changed: `-Wdesignated-init` is on by default.

- Changed: declarators of one `auto` declaration that infer different types are an error.

- Added: `-Wold-style-definition` reports an identifier-list parameter whose promoted type does not match the prototype, and `-Wattributes` reports `[[gnu::aligned]]` or `[[gnu::packed]]` after a closing brace.

- Changed: a designator into a whole struct or union value, as in `{[0] = s, [0].x = 1}`, keeps the other members, bit-fields included, instead of zeroing them. A union keeps its bytes.

- Fixed: `-Woverride-init` warns once for each overridden initializer, including `{[0] = 1, [0] = 2}`, overlapping ranges and a positional value over a designated element.

- Fixed: an initializer that overrides an earlier one, as in `{[0] = {7, 8}, [0] = {1}}`, drops the values it replaces, including those of a union member switched away from.

- Fixed: the value under a range designator is evaluated once, as in `{[0 ... 2] = f()}`, and its errors and warnings are reported once.

- Fixed: a flexible array member takes designators in more than one list, as in `{.a[1] = 1, .a[3] = 2}`.

- Fixed: a positional initializer after a designator chain, as in `{[2].x = 1, 7}`, parses.

- Fixed: values after a range designator fill only past the last index of the range.

- Fixed: a braced string literal, as in `{"abc"}`, initializes the whole character array.

- Fixed: a string literal initializing an array of another element width is an error, and `char *a[][1] = {"ab"}` compiles.

- Added: pragma handlers. `[[cccc::comptime(pragma("ns", "name"))]]` on a comptime function handles `#pragma ns name`, as a line or a `begin`/`end` block. See `docs/macros-pragmas.md`.

- Added: `#pragma cccc reader name` passes a reader a raw block, or with a quoted path a whole file.

- Added: `#pragma cccc comptime include` and `#pragma cccc shared include`.

- Changed: a pragma in a namespace that has handlers, with no handler at that point, is an error instead of an ignored-pragma warning.

- Added: attribute handlers have namespaces. `[[cccc::comptime(attribute("ns", "name"))]]` defines `[[ns::name]]`, one function may handle several, and `AttrTargetNamespace`/`AttrTargetSpelling` say which was used. See `docs/macros-attributes.md`.

- Added: `@name` is shorthand for `[[name]]` when `name` is a C23 standard attribute and `[[cccc::name]]` otherwise; `@ns::name` is `[[ns::name]]`. See `docs/attributes-syntax.md`.

- Changed: a handler is reached only through its namespace. Write `@name` or `[[cccc::name]]` where `__attribute__((name))` or `[[name]]` was used.

- Changed: a handler in the `gnu`, `clang` or empty namespace, one taking a built-in `cccc` or C23 standard name, or a second one for the same namespace and name is an error instead of being ignored.

- Fixed: `[[noreturn]]` after `#include <stdnoreturn.h>` was an error.

- Fixed: a test, setup, teardown or build function keeps its name when a later attribute takes arguments.

- Fixed: a `const`, deprecated or otherwise annotated use of a struct or union declared before its definition stayed incomplete, so `sizeof` and copies of it were wrong.

- Added: `__attribute__((mode(m)))`, `may_alias` and `transparent_union`, which were errors. System glibc headers using them compile with `-I`. See `docs/attributes-layout.md`.

- Changed: pass-through attributes, `weak` and `alias` on a typedef, struct, union, member or pointer are ignored with a `-Wattributes` warning. `__declspec` is accepted after `struct` and `union`.

- Added: `weak` and `alias`. A strong definition replaces a weak one, an undefined weak symbol has a null address, and an alias names its target. See `docs/attributes-ignored.md`.

- Changed: `visibility`, `section`, `target`, `always_inline`, `noinline`, `flatten`, `cold`, `hot`, `used` and `__declspec(...)` are printed in `-m` and `-c=native` output instead of being dropped, so the host compiler may now reject a combination it did not see before.

- Fixed: `-m` and `-c=native` keep the `asm("symbol")` label of a global variable.

- Added: operator definitions. `[[cccc::operator("sp", infix, precedence, associativity)]]` on a function, and the `prefix` and `postfix` forms, bind a punctuator spelling to it; `[[cccc::comptime(operator(...))]]` does the same for a comptime function. See `docs/macros-operators.md`.

- Added: `a <=> b` is -1, 0 or 1 for arithmetic and pointer operands, and `^^name` is `__cccc_reflect(name)`. Neither needs an include. See `docs/macros-operators.md`.

- Fixed: a host function that returns `bool`, `char`, `short` or `int` no longer leaves junk in the upper bits of the result, so a false `bool` could test true on x86_64.

- Changed: `MakeVarRef` stops the compile on an unknown name instead of returning `NULL`, which silently built an empty `return`. Use `FindGlobal` to probe.

- Fixed: code built by a file-scope comptime call can name a runtime global with `MakeVarRef` or `Quote()`. `static` and `constexpr` globals cannot be named this way.

- Fixed: `GetType`, `FindType` and `TypeExists` accept `"struct X"`, `"union X"` and `"enum X"`, which match only a tag of that kind.

- Fixed: `FindGlobal`, `GlobalCount` and `GlobalAt` see definitions that earlier comptime calls, syntax macros and readers generated.

- Fixed: comptime lookups see runtime declarations that use a syntax macro or reader, once expanded, including those made or hoisted by an expansion. Declarations that only use a macro's name as an ordinary identifier are visible too, and a hoisted declaration no longer becomes part of the one before it.

- Changed: in comptime code, mixing up reflection handles (`Node *`, `Type *`, `Obj *`, `Member *`, `EnumConstant *`, `TokCursor *`, `Reader *`, `AttrTarget *`, `Token *`) is a compile error, as is converting a handle to a number or unrelated pointer, or the reverse. `void *`, `bool` and null constants are still allowed.

- Changed: an unknown `__attribute__`, `gnu::` or `clang::` attribute is an error instead of a warning, so an unsupported layout attribute is never silently dropped. Unknown unscoped and other-namespace attributes still warn.

- Fixed: `Quote()` splices a statement node written as `$1;`, such as a function body block, in any statement position; it failed with "unsupported expression node kind". A statement node used as an expression is an error naming the placeholder.

- Added: functions from `-l` libraries and `dlsym` take and return structs by value; they used to receive garbage or crash. Unions, bit-fields, packed structs and a few other shapes are rejected.

- Fixed: assigning, initializing, returning, passing or casting between incompatible struct, union and scalar types is an error. Some of these used to compile and copy the wrong bytes, and assigning a number to a struct crashed.

- Fixed: `DumpAstGen` and `DumpAstGenToString` print `Make*` builder calls that compile, including node kinds as `NK_*`, cast types and string literals.

- Added: `<stddef.h>` defines `max_align_t`.

- Fixed: under `-c=native`, a program that defines its own `alloca` calls it, not the host compiler's builtin.

- Fixed: `__builtin_alloca_with_align` honours its alignment, in the VM and in `-c=native`, `-c=generated` and `-m` output. An alignment that is not a constant power of two from 8 to 2147483648 bits is an error.

- Fixed: in the VM, `malloc`, `calloc`, `realloc`, `alloca`, VLA and `__block` storage is aligned to 16 bytes instead of 8, as `__int128` needs.

- Changed: `-c=native`, `-c=generated` and `-m` output carries `pure`, `const` and `malloc` on function declarations, so the host compiler may drop or merge calls to such functions.

- Fixed: `pure` or `const` on a function returning `void` is ignored with a `-Wattributes` warning; its calls used to be skipped.

- Added: the C23 `[[unsequenced]]` and `[[reproducible]]` attributes. They are recognised (`__has_c_attribute` is `202311L`) and have no effect; in `[[ ]]` form they go after a function declarator, with a `-Wattributes` warning anywhere else.

- Changed: `alloca` is no longer declared implicitly, so calling it without a declaration is an error and the name is yours to define. Use `__builtin_alloca`.

- Added: syntax macros. `[[cccc::comptime(syntax("name pattern..."))]]` (pattern form) and `syntax("name")` (cursor form, with a `TokCursor`) register a comptime function that rewrites the tokens after `name` before the parse. See `docs/macros-syntax.md`.

- Added: readers. `[[cccc::comptime(reader("name"))]]` turns `` name`text` `` into tokens, with `ReaderError` for errors inside the text; backtick text is one line or triple-fenced. See `docs/macros-readers.md`.

- Added: token quotes. Backtick text inside a comptime function is a `Token *` template with `${...}` splices, read and built with `Tokenize` and the `Tok*` cursor functions.

- Changed: `examples/ccccl/`, a Lisp compiled to C, is a `lisp` reader written inline in a C file. Reading `.lisp` files through `CCCCL_LISP_PATH`, its `build.c` and the example programs, and top-level expressions with a synthesized `main` are removed.

- Fixed: in the VM, a function built by a file-scope comptime call read and wrote the wrong memory for a global declared `extern` in a `shared` block.

- Fixed: a file-scope comptime call, syntax macro or reader no longer fails with `unknown type name 'va_list'` when `<stdio.h>` is included in a `shared` block.

- Changed: the comptime capability classes are `fs`, `process`, `dlopen` and `thread` (plus `all`). `process` holds `system`, `getenv`, `atexit` and `at_quick_exit`; `exec`, `env`, `signal`, `net` and `ipc` are unknown classes in `--comptime-allow` and `comptime-allow = [...]`. Comptime binds only the host data objects it lists, and the table of host ranges has a fixed size (an overflow is the error `too many comptime host data objects`).

- Changed: a macro a user file defines does not expand inside `reflection.h`, so `#define Node ...` or `#define VM 1` no longer breaks comptime. File-scope macros still reach comptime code. `GlobalCount()` and `GlobalAt(i)` list the program's globals without the compiler's string-literal globals (`.L..N`).

- Changed: the VM runs comptime through one hook table and one run entry instead of calling the comptime engine directly, and the core no longer knows the builtin list (`tests/smoke/core_macros_seam.sh` checks it).

- Added: `RegisterPass(kind, pass)` and `RegisterMemberHook(ty, member, hook)` as the public registration calls, with a named `PassKind` enum.

- Added: node setters for editing a body in place from a pass: `NodeSetLhs`, `NodeSetRhs`, `NodeSetBody`, `NodeSetNext`, `NodeSetCond`, `NodeSetThen`, `NodeSetElse`, `NodeSetInit`, `NodeSetInc`, `CallSetArg` and `ReplaceNode`. A pass that edits a body this way and returns `NULL` gets the body retyped, its labels bound and its address-taken locals marked. See `docs/macros-passes.md`.

- Changed: `GetNodeKind`, `GetNodeType`, `GetTypeKind`, `GetAttrTargetKind` and `GetConstexprValue` are `NodeKind`, `NodeType`, `TypeKind`, `AttrTargetKind` and `ConstexprValue`; `FunctionAddParam`, `FunctionSetBody`, `FunctionSetStatic`, `FunctionSetInline`, `FunctionSetVariadic` and `FunctionPrototype` are `FnAddParam`, `FnSetBody`, `FnSetStatic`, `FnSetInline`, `FnSetVariadic` and `FnPrototype`.

- Removed: `Serialize`, `Deserialize`, `EnumToString` and `EnumFromString`, and the `WithBlock`, `WithStruct`, `WithSwitch` and `WithEnum` contexts. `BlockAddStmt`, `StructAddField`, `SwitchAddCase`, `SwitchSetDefault` and `EnumAddConstant` take the block, type or switch as their first argument. `WithFn` and `WithLoop` stay because they carry parser state.

- Added: typed passes. A comptime function registered with the internal `__builtin_register_pass` runs after the unit is parsed and expanded: a function pass `Node *pass(Obj *fn)` replaces a function's checked body with the body it returns (NULL keeps it), and a unit pass `void pass(void)` sees the whole program and can generate functions. The rewritten bodies are what `-m`, `-c=generated` and `-c=native` lower. See `docs/macros-passes.md`.

- Changed: the parser reaches comptime through one handler (`src/core/parse_site.c`) instead of calling the macro engine directly. A comptime function can be registered as a hook for `v.f(args)` and `p->f(args)` on a struct or union with no member `f` (the internal `__builtin_register_member_hook`); the hook builds the call and its result is typed in the surrounding expression.

- Changed: `MakeFuncCall` checks a call like a written one: too many or too few arguments, a struct or union argument of another type, `_Float16` through `...`, `error`/`warning` attributes and the format, `nonnull` and sentinel checks are reported at the macro call site. A callee declared `int f();` takes no arguments, as in C23 source.

- Fixed: passing a struct or union argument whose type differs from the parameter's is an error (`incompatible type for argument N`); it used to compile and read the wrong bytes.

- Removed: the `@name` attribute shorthand, the `^^name` reflect operator and backtick quasi-quote templates (backticks are token quotes and reader text). Write attributes as `[[cccc::name]]`, `[[name]]` or `__attribute__((name))`, reflect with the new `__cccc_reflect(name)` (a `Type *` for a typedef or tag, an `Obj *` for a variable or function) and quote with `Quote()`. An unknown `[[cccc::name]]` with no handler warns under `-Wunknown-attributes`; diagnostics name the attribute without an `@`.

- Removed: directive routes (`#include @comptime`, `@shared`, `@emit`, `@build` and `@test`, in `@`, `[[cccc::...]]` and `__attribute__` spellings, and `#define @shared` and friends), `@define` and the other `@directive` forms, per-file macro isolation, and the options `--comptime-include-all`, `--allow-comptime-pp-bleed` and `--emit-only`. Use `#pragma cccc comptime begin`/`end` for comptime-only includes, the new `#pragma cccc shared begin`/`end` for includes that reach both contexts, `#pragma cccc emit begin`/`end` (now also at file scope) for output-only directives, and `#ifdef __CCCC_BUILD_MODE__`/`__CCCC_TEST_MODE__` for mode gates. A file-scope `#define` is visible to comptime bodies, a `#define` inside one comptime body stays local to it, and system headers reach comptime only through a `comptime` or `shared` block.

- Removed: GPU kernels (`[[cccc::kernel]]`, `cccc_launch`, `<cccc/kernel.h>`, `--kernel-max-group-size`), the `[[cccc::global]]`/`local`/`constant`/`private`/`generic` address spaces, OpenCL C input (`.cl`, `-x cl`, `-cl-std=`, `<cccc/opencl.h>`), `cccc_visible_lanes`, and OpenMP (`-fopenmp`, `--openmp`, `<omp.h>`, `-Wopenmp`). `#pragma omp` is ignored, `-x` accepts only `c`, and `_Pragma` in a `Quote()` template is an error. The vector attributes are documented in [attributes-vectors.md](docs/attributes-vectors.md).

- Removed: the derive attributes (`@serialize`, `@to_json`, `@to_string`, `@equals`, `@ctor`, `@compare`, `@clone`, `@destroy`, ...), the `<cccc/derive.h>`, `<cccc/json.h>` and `<cccc/text.h>` headers, their automatic load and `--no-implicit-derive`. A name that was a derive attribute is an unknown attribute, as any other unknown name.

- Removed: struct methods and operator overloading (`[[cccc::method]]`, `[[cccc::static_method]]`, `[[cccc::operator]]`, methods and operators written in a struct body, `s.f()`, `T.f()`, `T(args)`, `RegisterMethod` and `RegisterStaticMethod`), the `<=>` operator, keyed arguments (`f(.name = v)`), `@default` on parameters and members, and member initializers in a struct body.

- Removed: Clang function overloading (`overloadable`, Clang's ranking, Itanium-mangled names), `enable_if`, `diagnose_if` and `pass_object_size`. The attributes are ignored with an `unknown attribute` warning. A bare function template name still converts to a function pointer from its target type.

- Removed: templates (`@template`, `@inst`, `@specialize`, `Name<T>`, parameter packs, `[[template]]`, `__template`, deduced function calls), the `InstantiateType`, `InstantiateFunction`, `InstantiateTypeWith` and `InstantiateFunctionWith` comptime builtins, and `-E` printing of the template markers.

- Removed: checked pointers (`[[cccc::single]]`, `array`, `ntarray`, `count`, `byte_count`, `bounds`, the `assume` and `dynamic` bounds casts, `_Checked`/`_Nt_checked` arrays and regions, `[[cccc::checked]]`, `[[cccc::unchecked]]`, `[[cccc::trusted]]`, `#pragma cccc checked`, `#pragma CHECKED_SCOPE`, `_Dynamic_check`), `--checked-pointers`, `-Wchecked-regions`, `-Wchecked-calls`, the `checked_pointers` config key, the built-in libc bounds table and the `CHKR`, `CHKNT`, `CHKAB` and `CHKDC` opcode families. `[[gnu::assume(e)]]` stays.

- Removed: the safety levels `-0` to `-3` and `--safety=`, the detectors (`--bounds-checks`, `--uaf-detection`, `--type-checks`, `--uninitialized-detection`, `--overflow-checks`, `--dangling-pointers`, `--alignment-checks`, `--provenance-tracking`, `--invalid-arithmetic`, `--stack-instrumentation`, `--stack-errors`, `--pointer-sanitizer`, `--memory-tagging`), stack and heap canaries (`--stack-canaries`, `--heap-canaries`, `--random-canaries`), `--memory-poisoning`, `--memory-leak-detection`, `--control-flow-integrity`, `--test-run`, `--format-string-checks`, `#pragma cccc config`, the `-C` and `-b` test-flag spellings and the `test_safety` test area. The VM heap (`-V`), `--thread-safety`, `--trap-fp-divzero`, double-free detection and `__builtin_*_overflow` stay. `__builtin_dynamic_object_size` answers only for heap and `alloca`/VLA storage; a stack object seen through an opaque pointer gives the conservative value.

- Removed: SIMD vectors (`vector_size`, `ext_vector_type`, `neon_vector_type`, `neon_polyvector_type`, component selectors, `__builtin_shuffle`, `__builtin_convertvector`, the vector registers and opcodes, `-mavx`, `-mavx2`, `-mavx512f`). The four vector attributes are errors and `__has_attribute` is 0 for them.

- Removed: decimal floating point in the VM (`CCCC_HAS_DECIMAL`, the Intel BID library and `tools/fetch_intel_bid.sh`, `<decimal_math.h>`, `strtod32/64/128`, `%Hf`/`%Df`/`%DDf` in `printf`/`scanf`, `__builtin_decimal_to_chars`, `__builtin_infd*`/`__builtin_nand*`, the `DEC*` macros and `__STDC_IEC_60559_DFP__`) and the multi-word `_BitInt` runtime in the VM. `_Decimal32/64/128` and `_BitInt(N>128)` parse, type-check and lower to `-c=native`/`-m`/`-c=generated` output; the VM refuses them with an error naming `-c=native`. The VM runs `_BitInt(N<=128)` and `__int128` on the host's `__int128`. Constants are folded up to 128 bits: a decimal is lowered as written and an integer constant expression that needs a wider value is an error. A `_BitInt(N>128)` static initializer must be a constant that fits in 128 bits.

- Removed: reading the host's system headers (`--use-system-headers`, `--sysroot`, `--no-builtin-includes`, `-i`/`--isystem`, `-F`/`--framework-path`, `--iframework`, framework includes, `--no-layout-guards`), the `__cccc_host_*` passthroughs and `<Availability.h>`. Includes resolve through `-I` and the bundled headers. The `UseSystemHeaders`, `AddSystemInclude` and `AddFrameworkPath` build calls, the `ouroboros` and `bench_memory` build targets and `tools/bench.py --selfhost` are gone, so cccc no longer builds itself.

- Removed: `--output-compiler`, `--compiler-family`, `--attr-target`, `--emit-cccc` and `-Wtarget-compiler`, and the gcc and clang columns of `__has_attribute`, `__has_c_attribute` and `__has_builtin`, which answer for what cccc supports. `-E` prints cccc attributes as nothing, standard attributes as `[[name]]` in C23 and as GNU attributes before it, and other attributes as `__attribute__`.

- Changed: where gcc and clang disagree, cccc now takes one reading. `__builtin_types_compatible_p(_Atomic int, int)` and an `_Atomic` array element are `0`; a cast to an `aligned(N)` typedef keeps `N`; two `aligned(N)` variants meet at the plain type; `int f(...)` before C23 is an error. `__CCCC_COMPILER_FAMILY__` is gone.

- Changed: `mode`, `transparent_union` and `may_alias` are errors, and `__has_attribute` reports 0 for them.

- Removed: fortified libc support. `__builtin___*_chk` and the `__*_chk` entry points (`__memcpy_chk`, `__snprintf_chk`, `__fgets_chk`, ...) are gone, so `_FORTIFY_SOURCE` headers no longer route through cccc.

- Removed: the legacy `__sync_*` builtins, the pointer forms of `__atomic_load`/`store`/`exchange`/`compare_exchange`, `__atomic_{add,sub,and,or,xor,nand}_fetch`, `__atomic_fetch_nand`, `__atomic_test_and_set`, `__atomic_clear`, `__atomic_is_lock_free`, `__atomic_always_lock_free`, `__builtin_atomic_exchange`, `__builtin_reg_class`, `__builtin_debugtrap`, `__builtin_expect_with_probability`, `__builtin_os_log_format`, `__builtin_os_log_format_buffer_size` and `__builtin_bzero`. Use `__atomic_*_n`, `__atomic_fetch_{add,sub,and,or,xor}` and `<stdatomic.h>`; `__builtin_trap()` enters the debugger as `__builtin_debugtrap()` did.

- Removed: the POSIX headers and the guest POSIX runtime (`<unistd.h>`, `<pthread.h>`, `<fcntl.h>`, `<dirent.h>`, `<poll.h>`, `<termios.h>`, `<getopt.h>`, `<regex.h>`, `<glob.h>`, `<fts.h>`, `<spawn.h>`, `<aio.h>`, `<mqueue.h>`, `<sched.h>`, `<search.h>`, `<pwd.h>`, `<grp.h>`, `<iconv.h>`, `<ndbm.h>`, `<netdb.h>`, `<xlocale.h>`, `<sys/*.h>`, `<arpa/*.h>`, `<net/*.h>` and `<netinet/*.h>`), their natively registered functions, the canonical `_SC_*`/`_PC_*`/`SCHED_*`/`POLL*` numbering, obstack and the `SIGEV_THREAD`/aio/mqueue async delivery path. cccc offers the C23 library headers, `<dlfcn.h>` and `<cccc/...>`; a call to a removed function is an undeclared-function error. `<threads.h>` no longer includes `<pthread.h>` (`thrd_t` is a `void *`, `tss_t` an `unsigned int`) and still runs on host pthreads. Use `_Exit` for `_exit`, `timespec_get` and `thrd_sleep` for `clock_gettime` and `nanosleep`, and `<threads.h>` for pthreads.

- Removed: the non-C23 extras from the kept headers and the predefined feature-test macros. `<stdio.h>` loses `asprintf`, `vasprintf`, `dprintf`, `vdprintf`, `fdopen`, `getline`, `getdelim`, `open_memstream`, `popen`, `pclose`, `fileno`, `fseeko`, `ftello`, the `flockfile` family, the `*_unlocked` functions, `ssize_t` and `off_t`; `<stdlib.h>` loses `setenv`, `unsetenv`, `putenv`, `realpath`, `ptsname_r`, `posix_memalign` and `reallocarray` (and the `PMEMA`/`REALCA` opcodes); `<string.h>` loses `strtok_r`, `strsignal`, `strlcpy`, `strlcat` and `explicit_bzero`; `<time.h>` loses `clock_gettime`, `clock_settime`, `clock_getres`, `clock_nanosleep`, `nanosleep`, `asctime_r`, `ctime_r`, `CLOCK_*` and `clockid_t`; `<signal.h>` keeps `signal`, `raise`, `sig_atomic_t` and the signal numbers, and loses `sigaction`, `sigset_t`, `siginfo_t`, `kill`, `sigprocmask` and `SA_*`; `<locale.h>` loses `locale_t`, `newlocale`, `duplocale`, `freelocale`, `uselocale`, `LC_*_MASK` and `LC_MESSAGES`; `<ctype.h>` loses the `_l` functions; `<wchar.h>` loses `wcpcpy`, `wcpncpy`, `wcslcpy`, `wcslcat`, `mbsnrtowcs`, `wcsnrtombs`, `wmempcpy` and `fgetws_unlocked`; `<setjmp.h>` loses `sigsetjmp` and `sigjmp_buf`. `_POSIX_C_SOURCE`, `_XOPEN_SOURCE`, `_DEFAULT_SOURCE` and `_DARWIN_C_SOURCE` are no longer predefined. Use standard C names; `gmtime_r`, `localtime_r` and `timegm` stay.

- Removed: `--posix-emulation`, the `CCCC_HAS_NDBM` build option, the `-liconv` link under `-c=native` and the comptime capability classes `net` and `ipc` (`--comptime-allow` rejects them as unknown classes). The remaining classes are `safe`, `fs`, `exec`, `env`, `dlopen`, `thread` and `signal`, and comptime host data is `stdin`, `stdout` and `stderr`.

- Changed: `printf`/`scanf` format checking, including the `format` attribute, follows `-Wformat` (and so `-Wall`).

- Changed: `-P` is accepted and ignored (`-E` never prints line markers). The docs for `-V`, the VM heap and `--thread-safety` moved to [vm-heap.md](docs/vm-heap.md), [threading.md](docs/threading.md) and [ffi.md](docs/ffi.md).

- Fixed: `__has_builtin` is 1 for every builtin cccc accepts, including `__builtin_nans`, `__builtin_atomic_thread_fence` and `__c11_atomic_fetch_add`; it was 0 for those.

- Added: gcc's and clang's statement assumption, `[[gnu::assume(e)]];`, `[[clang::assume(e)]];` and `__attribute__((assume(e)));`. The expression is type-checked and not evaluated. `__attribute__((assume(e)))` was an error. `-E` prints the vendor spellings as written, and `assume` anywhere but an empty statement is ignored with a `-Wunknown-attributes` warning. See [attributes.md](docs/attributes.md).

- Changed: a `[[ns::name]]` attribute applies only in the namespaces it has: standard ones unscoped or under `gnu::`, GNU ones under `gnu::`, cccc ones under `cccc::` or unscoped, and Clang ones under `clang::`. A known name elsewhere, such as `[[cccc::packed]]`, `[[acme::packed]]` or `[[aligned(16)]]`, is ignored with a `-Wunknown-attributes` warning, on by default, that names its spelling (`write [[gnu::packed]]`), and `-E` prints it as written. `__has_c_attribute(ns::name)` follows the same rule, so `__has_c_attribute(packed)` is 0. `__attribute__((name))` and `@name` are unchanged. See [attributes-syntax.md](docs/attributes-syntax.md#namespaces).

- Fixed: attribute namespaces follow each compiler. `[[gnu::unavailable]]` and `[[gnu::optimize(...)]]` (gcc's spellings) and `[[clang::always_inline]]` and `[[clang::noinline]]` (Clang's) apply instead of being ignored; `[[gnu::nodiscard]]`, `[[gnu::maybe_unused]]` and `[[gnu::no_unique_address]]`, which neither compiler has, are ignored with a warning. `__deprecated__` is the standard attribute. See [attributes-syntax.md](docs/attributes-syntax.md#namespaces).

- Fixed: a GNU attribute after a pointer qualifier, `void *const __attribute__((aligned(8))) p`, was `expected ','`.

- Fixed: in a `--testing` file, a fatal error inside a declaration in one `error =` test could leave the next test's declaration-time checks off, so its expected error was not reported.

- Removed: `PATH_MAX` from `<limits.h>` (`realpath` is gone), and the `-c=native` include fixups that only served the removed POSIX headers.

- Removed: `QuoteLazy`, `QuoteLazyN` and the deferred-template machinery. Attach a loop body with `WithLoop(loop) { LoopSetBody(loop, Quote(...)); }` so its `break`/`continue` bind to the loop.

- Removed: the `AsmTemplate`, `AsmOperandConstraint` and other `Asm*` inline-asm accessors, and `MarkAsBuildTarget` (use `AddAttribute(fn, "cccc::build_target(kind=native)")`).

- Fixed: under `-c=native`, `tss_create` wrote the host's key into the `tss_t`, which overran it on macOS, where `pthread_key_t` is eight bytes and `tss_t` is four.

- Fixed: an error inside the initializer of an array of unknown size was reported twice.

- Fixed: a negative array designator index in an initializer crashed the compiler.

- Fixed: a `--test-timeout` while a test used threads could crash or hang the test run.

## [0.37.1] - 2026-11-24

- Added: `-Wpedantic` warns about `T(args)` and `Name<T>(args)` as a constructor call, and `-Werror=pedantic` rejects it; `T.new(args)` is not diagnosed.

- Fixed: `sizeof(Point(7))` and `(Point(q)).x` report `'Point(...)' is read as a type here; write Point.new(...) to construct` for a type with a `new` method, in place of `expected ')'`. Valid function types such as `sizeof(Point(int))` are unchanged.

## [0.37.0] - 2026-11-24

- Fixed: an error in a struct or union initializer, `P p = foo(1);` with `foo` undeclared, was reported twice.

- Added: `T(args)` and `Name<T>(args)` call the type's `new` method, so `Point(3, 4)` and `Cell<int>(42)` are `Point.new(3, 4)` and `Cell<int>.new(42)`. `T` is a typedef name or a template instance, and `@ctor` or a static `new` supplies the method; without one the call is an error that suggests `@ctor`. Where C reads a type first, `Point(x);` is still a declaration. See [derive.md](docs/derive.md#calling-it-as-t).

- Fixed: `template 'Name' is a type, not a function` and `is a function, not a type` pointed at an unrelated line for a `Name<T>` spelling; they now report at the template name.

- Fixed: an element pattern over a type pack in an instance argument list, `f<Ts *...>()` and `@inst(Ts *...) f`, or in an unnamed parameter, `int (*fp)(Ts *...)`, was read as a fold over `*` inside a template body (`'(' is not a template`).

- Removed: the postfix spelling `Name@(T)`. Write `Name<T>` or `@inst(T) Name`. `cccc -E` prints an instance as `@inst(Args) Name`, and the instance-clash message as `Name<Args>`. `@inst(int) Vec<int>` is an error: an instance takes its arguments once.

- Fixed: a parameter pack in an argument list, `f<Ts...>()`, `Name<T, Ts...>` and `Name<Ts..., T>`, failed with `expected a name after '...'` inside a template body.

- Fixed: a function or typedef template calling itself as `f<T>(...)` in its own body read `<` as less-than (`invalid operands to *`); the template name followed by `<` is no longer renamed to the instance.

- Fixed: an undeclared type name inside a function reports `unknown type name 'Foo'` for `Foo y;`, `Foo *y;`, a `for` initializer and a cast followed by an operand, `(Foo)x`. It used to report `undefined variable 'Foo'` followed by `expected ';'`. `(Foo)-1`, `(Foo)(x)`, `sizeof(Foo)` and `_Alignof(Foo)` can also be expressions, so they still report `undefined variable`.

- Added: the Checked C spellings `_Ptr<T>`, `_Array_ptr<T>` and `_Nt_array_ptr<T>`, with a bounds declaration after the declarator, `_Array_ptr<int> a : count(n)` (also `byte_count(e)` and `bounds(lo, hi)`), on variables, parameters, struct members and function results. They name the same types as `[[cccc::single]]`, `[[cccc::array]]` and `[[cccc::ntarray]]` with their bounds attributes.

- Added: `Name<T>` and `f<T>(...)` instantiate a template: `Vec<Vec<int>> v;`, `max<int>(1, 2)`, `Box<int>.wrap(3)`, `@specialize(Pair<T, Vec<U>>)`, and a default such as `@template(T, U = Pair<T, int>)`. A `<` starts an argument list only after the name of a template defined earlier and not hidden by a variable; a closing `>>` closes two lists. A constant argument containing `>` goes in parentheses. The docs and README examples use `<>`; `@inst` still works.

- Fixed: inside a struct or union template's body the bare template name stands for the instance, as `struct Name` already did: `static Box wrap(T v) { return (Box){v}; }`, `Box *next;`. It used to fail with `expected ','`. A diagnostic on a method written in a struct body now shows that method's line instead of the struct's. See [templates.md](docs/templates.md#inside-a-template).

- Fixed: an undeclared type name in a declaration reports `unknown type name 'Foo'` with the caret on it, for `Foo x;`, `Foo *p;`, a return type, a parameter, a struct member and a `typedef`. It used to report `expected ','`.

## [0.36.0] - 2026-11-20

- Added: `-Woverride-init` (in `-Wall`) warns when an initializer element assigns a variable that has a member's name, such as `{.a = 1, b = 3}`. The code is valid C, since `b = 3` assigns the local `b` and initializes the next member with the result, but it is almost always a missing `.`. Parenthesize the assignment, `(b = 3)`, to keep it. See [warnings.md](docs/warnings.md).
- Fixed: taking the address of a function that is declared but never defined reports `undefined function: NAME`, as a direct call does; it used to leave a null pointer whose call printed a stack overflow. Calling a null function pointer reports `call through a null function pointer`. See [native-differences.md](docs/native-differences.md).
- Added: a block can declare `overloadable` functions, as in Clang. The functions a block declares for a name are the set there and hide the file's set, a plain function, a variable and a function template of that name until the block ends; a function declared in a block and defined later at file scope joins the file's set. An `overloadable` nested function definition is an error. See [attributes-overloadable.md](docs/attributes-overloadable.md#block-scope).
- Added: a bare function template name converted to a function pointer deduces the template from the pointer type, as in C++: `double (*p)(double) = twice;`, an assignment, a cast, a `return`, a function-pointer argument. The return type takes part, so `int (*z)(void) = zero;` deduces `T`. When the name also has `overloadable` functions, a function of the target's type wins and the template answers any other target. See [templates-deduction.md](docs/templates-deduction.md#naming-a-template-without-calling-it).
- Added: a function template can share its name with an `overloadable` set. A call ranks the template's deduced instance with the set's functions, as in C++: an exact parameter match wins, a function wins a tie, and a template whose arguments do not deduce is no candidate. An empty-pack function instance is named `f_` rather than `f`. See [attributes-overloadable.md](docs/attributes-overloadable.md#templates).
- Added: `overloadable` functions can be `[[cccc::method]]`, `[[cccc::static_method]]` and `[[cccc::operator]]` functions, in a file or in a struct body. Several of them can share a method name or an operator, and the call (`v.f(x)`, `T.f(...)`, `a * 2`, `a[i]`) picks one by ranking its arguments or operands; an exact match comes first. See [attributes-overloadable.md](docs/attributes-overloadable.md#methods-and-operators).
- Added: an `overloadable` function can have `@default` parameters, and a call of an overload set can use keyed arguments (`f(.w = 3)`). An omitted default is not ranked, and a key that names no parameter of a function rules that function out; the candidate lists in the errors show parameter names and defaults. See [attributes-overloadable.md](docs/attributes-overloadable.md).
- Fixed: the comptime program keeps its own overload sets, so a comptime handler that runs while the runtime program is parsed (every `@default` parameter) no longer discards the overloadable functions declared so far.
- Added: a function name that stands for several `overloadable` functions converts to the one whose type the target names, as in Clang: `int (*p)(int) = f;`, `&f`, `(int (*)(double))f`, an assignment, a `return`, a function-pointer argument, including one to another overloaded function. Any other use is an error. See [attributes-overloadable.md](docs/attributes-overloadable.md).
- Fixed: cccc frees its template registries, overload sets, member-pack and spliced-aggregate tables, template binding scopes, preparse scopes and `atexit` handler lists when it exits. They leaked on every run that used templates, overloadable functions or comptime calls, which failed 74 files in the macOS leak pass. See [test-infrastructure.md](docs/test-infrastructure.md).
- Fixed: a `StepTimeout` kills every process below the step, including the steps of a nested `--build`, which run in process groups of their own and used to keep running after the step was reported timed out. See [build-steps.md](docs/build-steps.md).
- Fixed: on Linux, `testcheck`'s timeout also kills a descendant that daemonised before the timeout, which used to survive. macOS still misses it. See [test-infrastructure.md](docs/test-infrastructure.md).
- Fixed: a signal sent to the `--build` driver alone (`kill -TERM <pid>`, a CI cancel) reaches the per-target children of `--build-jobs`, the compiler children of the compile pool and the serial path's compiler, as `Ctrl-C` always did, instead of leaving them running. See [build-steps.md](docs/build-steps.md).
- Fixed: `testcheck` kills the whole process tree under a test that times out, including descendants in a process group of their own (every `--build` step), instead of only the test's own group. See [test-infrastructure.md](docs/test-infrastructure.md).
- Fixed: in a `RunCustom` command `a & b`, only `a` runs in the background; `b` runs in the foreground and its exit status is the step's. Both used to be backgrounded, so `sleep 1 & false` succeeded.
- Fixed: a `RunCustom` step's `cmd &` job stays in the step's process group, so a `StepTimeout` or an interrupt kills it, and the step waits for it before finishing; it used to outlive both. A pipeline stage whose wait fails reports the step as failed rather than successful. See [build-steps.md](docs/build-steps.md).
- Fixed: a `--build` run whose wait for a child fails (`-j` compile and target pools, `PkgConfig`) fails the build and names the lost targets, instead of abandoning them in flight and reporting success.
- Fixed: interrupting a `--build` run with `Ctrl-C`, `SIGTERM` or `SIGHUP` tears down the running custom step's command instead of leaving it alive. Every step runs in its own process group and the driver forwards the signal there; a signal the build already ignores stays ignored, so `nohup` still works. See [build-steps.md](docs/build-steps.md).
- Fixed: the macOS leak pass checks the 36 files it used to skip. A child forked by cccc stops itself at exit under `leaks -atExit` and never resumed, so each of those files burnt the full 600s timeout and was reported as `SKIP`; a stopped child is now continued, and every leak-checked file is capped with a timeout. See [test-infrastructure.md](docs/test-infrastructure.md).
- Fixed: the macOS leak pass checks the POSIX suite. It runs a `cccc_leaks` build whose guest `wait`, `waitpid`, `wait3`, `wait4` and `waitid` continue a child the guest forked that stopped itself at exit, unless the guest asked to see stops.
- Fixed: a test with an `expect_stdout`/`expect_stderr` pattern captures its output through a temp file rather than a pipe, in the VM and under `--testing=native`, so the runner no longer hangs when the test writes more than a pipe buffer, or when a process that inherited the redirected descriptor (a sanitizer's symbolizer) outlives it.
- Added: `StepTimeout(t, secs)` caps a `RunCustom` step's wall-clock time. The step runs in its own process group and the group is killed when the limit passes, so a wedged command fails the step instead of stalling the build. `test_tsan` caps each suite. See [build-steps.md](docs/build-steps.md).
- Fixed: an attribute that takes no arguments is accepted with an empty argument list (`__attribute__((__malloc__()))`), as GCC and Clang accept it. The macOS SDK's `<xpc/base.h>` spells every zero-argument XPC attribute that way, so `<xpc/*.h>` now parses under `--use-system-headers`.
- Fixed: the sandbox host test skips a Homebrew `gcc` that cannot link outside the sandbox, instead of reporting it as a sandbox failure.
- Fixed: the build finds libffi through the SDK's own ffi directory on macOS, and ignores a `pkg-config` include path that holds no `ffi.h`. A `libffi.pc` naming an SDK a toolchain update has removed no longer stops the build at `fatal error: 'ffi.h' file not found`. See [install.md](docs/install.md).
- Fixed: a call through a function pointer to a host function can take and return `_Float16` (`_Float16 (*f)(_Float16) = __sqrtf16;`); the arguments and result were read from the wrong registers.
- Fixed: a string literal or floating constant in an `#if` is an error (`token "abc" is not valid in preprocessor expressions`, `floating constant in preprocessor expression`) instead of a crash or a silent 0.
- Fixed: `-D'F(x)=40'` defines the function-like macro `F`; it was an object-like macro named `F(x)`. A variadic list (`-D'V(...)=__VA_ARGS__'`) works, and a malformed parameter list is an error.
- Fixed: `-U'F(x)'` undefines `F`, as `-UF` does; the parameter list was part of the name looked up.
- Added: functions overloaded by parameter types through Clang's `__attribute__((overloadable))`, also written `[[clang::overloadable]]` and `@overloadable`. A call picks the best candidate, ranked as in C++ with Clang's C rules (`float` and `double` promote to `long double`, a string literal is `char *`), and reports `no matching function` or `ambiguous` with the candidates listed. Every function of the name but one carries the attribute; the unmarked one keeps its plain name. Marked functions take their Itanium names (`_Z5twiced`), as in Clang, so `-m` and `-c=native` output links against Clang-built overloads and the reverse. The attribute takes the `clang::` namespace in `[[ ]]` form; `[[overloadable]]` is ignored with `-Wattributes` and `[[gnu::overloadable]]` is ignored. `__has_attribute(overloadable)`, `__has_c_attribute(clang::overloadable)` and `__has_extension(attribute_overloadable)` are 1. See [attributes-overloadable.md](docs/attributes-overloadable.md).
- Added: `__attribute__((unavailable))` and `unavailable("message")` make a call to the function an error unless it sits in a statically dead branch.
- Fixed: a preprocessing number runs through underscores, so `10_15` is one token that pastes (`__MAC_##m`) and stringizes whole; the macOS SDK's `os/trace_base.h` no longer stops at "expected ')'".
- Added: `__builtin_os_log_format` and `__builtin_os_log_format_buffer_size`, so the macOS SDK's `<os/log.h>` includes under `--sysroot` and `os_log` builds with `-c=native`, `-m` and `-c=generated`. The host compiler encodes the log buffer; the VM rejects a call to either builtin.
- Fixed: `__builtin_constant_p` is 1 for a string literal, with or without a cast.
- Fixed: a variable-length array declared inside a statement expression stays in scope for the statements after it under `-c=native`, `-m` and `-c=generated`.
- Fixed: a number made up in an `#if` (an identifier read as 0, `defined`, `__has_*`, `__LINE__`) and a token made by `##` report at the token they replace, with the macro notes, instead of at a one-line file holding the new text. An invalid `##` paste reports at the macro use, and an `#if` that ends early reports on its own line as `found end of input`.
- Fixed: a call or cast that converts to or from `_Float16` is accepted inside a `sizeof`, `_Alignof` or `typeof` operand, which is never evaluated.
- Added: complex values pass to and return from functions, through function pointers and `va_arg`; they pass by address. `<complex.h>` declares `cabs`, `carg`, `cimag`, `conj`, `cproj`, `creal`, `cpow`, `csqrt`, `cexp`, `clog` and the trigonometric and hyperbolic functions and their inverses, each with `f` and `l` forms, so `&cabs` and `(cabs)(z)` name the function. The bundled `<tgmath.h>` dispatches complex arguments (`sqrt(z)`, `exp(z)`, `pow(z, w)`) and covers `acosh`, `asinh`, `atanh`, `cosh`, `sinh` and `tanh`. A conditional expression with complex operands is supported. A complex argument to a variadic host function such as `printf` is an error.
- Fixed: `_Float16` arithmetic is accepted inside a `sizeof`, `_Alignof`, `typeof` or `_Generic` controlling operand, and `_Float16 + int` has type `_Float16` (`float` and `double` operands win), so the SDK headers that size or select on `_Float16` expressions parse. The `_Generic` controlling expression is unevaluated, as in C.
- Fixed: a call through an Apple Block takes and returns `_Complex` values (`dc (^blk)(dc, dc)`); a complex result was "unsupported complex expression" and a complex argument was passed wrong.
- Added: `_Float16` values. The `f16` literal suffix, `FLT16_*` and `__FLT16_*`, conversions to and from every other type, arithmetic that rounds to half after each operation, comparisons, truth tests, `++`/`--` and compound assignment, parameters and results, and non-zero initializers all work, in the VM and under `-c=native`. A `_Float16` passes to and from registered host functions as a float carrying its 16 bits, so the macOS SDK's `<tgmath.h>` builds under `--sysroot` and its `_Float16` overloads run (`sqrt`, `fabs`, `fma`, `nextafter` and the rest of the `__*f16` functions). A `_Float16` cannot go through `...`; convert it to `double`.
- Fixed: a call in the arguments of a block call (`blk(3, f(1), 2.0)`, `make()(f(1))`) no longer clobbers the block or the arguments placed before it; it stopped with "invalid indirect call target".
- Fixed: a function can return a block (`int (^make(int k))(int)`), and blocks can form arrays (`int (^table[3])(int)`) or come from a function pointer (`int (^(*get)(int))(int)`); the declarator stopped at "expected ')'".

## [0.35.0] - 2026-11-14

- Added: a partial specialization's pack variable can stand for the parameters before the pack that have no default, so `@specialize(Ts *...)` matches `@template(T, Ts...)` with every argument, the first included, a pointer. A constant pack variable over a parameter of another kind (`int... Ms` over `double D`) is an error.
- Fixed: partial specializations that differ only in which parameters their pack variable stands for are ordered by the arguments they can match, so `(int, Ts...)` and `(int, U, Us...)` over `(T, U = T, Us...)` report `redefinition of partial specialization`.

- Fixed: partial specializations whose constant variables differ only in type (`float F` and `double D`, `char N` and `long N`) are no longer a redefinition of each other; the narrower type is the more specialised partial.

- Changed: template instances, enumerators and the derived functions that follow are named with a single underscore, `Vec2_int`, `Vec2_int_new`, `Level_char_HIGH`, `S_in_f` for a block-scope type, instead of `__`. A `_BitInt`, `_Float16` or `_DecimalN` argument is spelled `BitInt`, `Float16`, `DecimalN`. A user name that now matches an instance name is a redefinition for the user to rename.
- Changed: `cannot name the instance` names both instances, such as `'Tuple_struct_a_struct_b' is the name of both Tuple@(struct_a, struct_b) and Tuple@(struct_a_struct_b)`.

- Fixed: a parameter `@default` on a function written in a struct body was rejected as given twice.
- Added: a static method is called through its type, `Vec2.make(3, 4)`. Write `static` on a function in a struct or union body, or bind a free function with `[[cccc::static_method(T)]]` (`[[cccc::static_method(T, name)]]` to name it). `T.f(...)` also calls an instance method with the receiver passed as the first argument, and `T` may be a typedef name, `struct S`, `union U` or a template instance (`Box@(int).wrap(7)`).
- Changed: `static` on a function in a struct body, other than an operator, makes a static method instead of giving it internal linkage; `s.f()` on it is an error that names `T.f(...)`.
- Added: the functions derive attributes generate are methods of their struct or union: `p.get_x()`, `Point.new(3, 4)`, `a.equals(&b)`, `p.to_json(buf, n)`, `dst.clone(&src)`, `Point.deserialize(buf)`. The method name leaves out the type and the prefix, and the function stays callable by name. A name already bound for the type is `method 'f' is already defined for this type`.
- Changed: `@getters`, `@setters` and `@accessors` name their functions `T_get_<field>` and `T_set_<field>` (`app_T_get_x` with a prefix), so two structs with a shared member name no longer collide. The methods are still `get_<field>` and `set_<field>`. `@accessors` on an unnamed struct needs a tag or typedef name.
- Added: `RegisterMethod(fn, type, name)` and `RegisterStaticMethod(fn, type, name)` bind a generated function as a method of a struct or union.

## [0.34.2] - 2026-11-13

- Fixed: `-c=native` with gcc on macOS builds programs that use `constructor(N)`/`destructor(N)`; gcc there has no priorities, so one constructor and one destructor call them in priority order.
- Fixed: `-c=native` zero-initializes a pointer to an anonymous struct with `(void *)0` instead of a cast to a new anonymous struct type, which gcc 14 and later reject.
- Fixed: `-c=native` and `-m` keep a pointer to a host pointer typedef (`pthread_t *`, `const pthread_t *`) spelled by its typedef name, not `void **`, so gcc accepts the assignments to it.
- Fixed: `--testing -c=native` on a file with no `main()` reports `use --testing=native` before the suite runs, instead of a linker error.
- Fixed: `-c=native` and `-m` write a block-scope struct, union or enum that a template instance uses as an argument once, at file scope, and the declaring function uses that definition. Before, the instance held an anonymous copy, so `@inst(struct S *) Vec` assigned `struct S **` to a different type (an error under gcc 14 and later) and a function template taking `T *` failed with `conflicting types` on its prototype and definition.

## [0.34.1] - 2026-11-13

- Added: a function template with `[[cccc::operator(sym)]]` is instantiated from the operand types, so one `operator+` serves every `Vec2@(T)`. An operator written in a struct template's body binds for each instance.
- Fixed: an operator written in the body of a struct completed after a forward declaration (`struct S; struct S { ... operator+ ... };`, or a `typedef struct S S;` first) was rejected with `needs a S or S * operand`.
- Fixed: a file-scope `@comptime` call that returns `Quote("{ ... }")` holding a `[[cccc::operator]]` or `[[cccc::method]]` function reported `is already defined`.
- Changed: the README derive example puts each attribute on its own line and uses an operator template in place of the per-instance `typedef` workaround.

## [0.34.0] - 2026-11-13

- Fixed: `__template` and `__specialize` are template keywords only before `(`. glibc's `mkstemp (char *__template)` stopped every `--use-system-headers` program on Linux with `a template cannot be typedef or extern`.
- Fixed: the `-c=generated` float-to-integer smoke test links `-lm` (`feraiseexcept` is in libm on glibc).
- Added: `docs/cpp.md` compares CCCC's templates, operators, methods, compile-time code, derived members and safety with their C++ counterparts.
- Changed: the README examples show a generic `Vec2` template with derive attributes, an operator and a method, and a comptime function that instantiates a template.
- Fixed: `-c=native` and `-m` no longer replay a header that uses the `@attribute` spelling (`struct P {...} @equals;`) or includes `<cccc/derive.h>`, `<cccc/json.h>` or `<cccc/text.h>`; the host compiler failed on `expected ';' after struct` or `'cccc/derive.h' file not found`. The header's types and functions come from the generated C.
- Fixed: a struct with a derive attribute (`@equals`, `@to_json`, ...) in a header that two inputs include links as one definition instead of failing with `redefinition of 'P_equals'`. Two different structs of one name in different inputs still do.
- Fixed: a `@comptime` function or variable defined in a header that two inputs include is one definition, not a `redefinition of`. This includes `<cccc/derive.h>`, so two inputs that each use a derive attribute build. A second definition of the same name with different text is `comptime function 'k' is already defined differently at a.c:1` (or `comptime variable`); two inputs with different `@comptime int cv = ...;` values used to share the last one silently.
- Fixed: the remaining comptime builders report a NULL required argument or bad input instead of doing nothing: `SwitchAddCase`, `SwitchSetDefault`, `FunctionSetStatic`/`Inline`/`Variadic`, `AddAttribute`, `GlobalVarSetInitData`, `GlobalVarSetStatic`, `EnumAddConstant`, the `With*` contexts and their `*Current*` forms outside a context, `Quote`/`QuoteN`/`QuoteLazy`/`QuoteLazyN`, `Instantiate*` and `PublishNode`. `GetComptimeInt`/`Float`/`Var`/`Ptr`/`Member` and `GetConstexprValue` report an unknown name or member instead of returning NULL or 0. `WithFn(NULL)` no longer crashes the compiler.
- Fixed: the comptime AST builders (`MakeBinary`, `MakeCast`, `MakeMember`, `MakeParamRef`, `FunctionSetBody`, `MakeFunction`, `MakeStruct` and the rest) report a NULL required argument, an unknown member or parameter name, or an input of the wrong kind with a message naming the builder, instead of returning NULL and building a function with a `return;` or no body.
- Fixed: `CompoundLiteral()`, `InitArray()` and `InitStruct()` report a NULL initializer or value (`CompoundLiteral: initializer 2 is NULL`) instead of dropping it, and `InitStruct()` reports a member name the type lacks instead of returning NULL.
- Fixed: a function generated with a `long long` return type (`MakeFunction("f", GetType("long long"))`) agrees with a later `long long f(void);` prototype. It reported `conflicting types`.
- Fixed: `MakeFuncCall()`, `MakeBlock()` and `NodeList()` report a NULL argument, statement or node (`MakeFuncCall: argument 2 is NULL`) instead of ending the list there, so a failed lookup no longer builds a shorter call. `MakeFuncCall()` also reports a callee that is not a function instead of returning NULL.
- Fixed: `-c=generated` writes the float-to-integer helper a generated function's cast calls (`(int)(x * 2.0)` called an undeclared `__cccc_f2i64`).
- Fixed: `-c=generated` writes the template function instances that generated code calls, with the types and bound-parameter constants they use. A generated function that called `twice__int` (from `InstantiateFunction()` or `Quote("@inst(int) twice(5)")`, at file scope or inside a function) was written without the instance, so the host compiler reported `call to undeclared function 'twice__int'`.
- Fixed: `MakeVarRef()` and `FindGlobal()` find an enum constant (`MakeVarRef("K")` for `enum { K = 20 };`). They returned NULL, so a call built with it as an argument lost the argument. A comptime function and a file-scope call see the constants of an anonymous enum, of a `typedef enum { ... }` and of an enum with a fixed underlying type (`enum E : unsigned char { ... }`), which the declaration index skipped.
- Fixed: with several input files, each input's file-scope calls may generate a `static` function or variable of the same name as another input's (`MakeFunction("helper", ...)` then `FunctionSetStatic()`). They stopped with `expected unique generated function name, got existing definition 'helper'`. Generated externals of one name are a link error (`redefinition of 'helper'`); one input still cannot generate a name twice.
- Fixed: a `static` function a file-scope call generates is callable from its input (`undefined function: helper`), and a generated `static` variable is private to its input (two inputs shared one object). `-c=native` renames a generated static that shares a name with another.
- Fixed: two inputs that each generate an external variable of one name crashed the linker (`Host C crash (SIGSEGV)`); they report `redefinition of 'counter'`.

- Fixed: with several input files, a type a file-scope call looks up by name (`GetType("Point")`, `InstantiateType("Box", "Point")`) is the declaration in the call's own input. Two inputs that include one header declaring `Point` shared the first input's copy.
- Fixed: with several input files, what a file-scope generator call declares stays in its own file. Two inputs that instantiate a template from their calls link into one instance (they stopped with `redefinition of 'twice__int'`), and two different `Box` templates that each instantiate `Box__int` keep their own types (`incompatible redeclaration of struct 'Box__int'`).
- Changed: a type, typedef or function prototype a file-scope generator call makes is visible in its own input file only. Another input declares a generated function itself (`int made(void);`) and no longer sees a generated typedef.
- Fixed: a checked-pointer parameter bound that names a file global (`count(g)`) resolves in a file that has a file-scope generator call. It reported `undefined variable 'g'`.
- Fixed: a declared name no longer sticks to the type it was declared with. A local after `int a;` or an `auto` variable is not checked for `-Wshadow` under the last declarator's name (it warned `declaration of 'y' shadows an outer variable` with nothing outer named `y`), and an `asm("sym")` label on one declaration no longer applies to later declarations that share its typedef (`extern T b;` then `int b = 4;` failed with `conflicting asm label`). `MakeTypedef()` of a scalar returns an alias type of its own, so `TypeName()` of it is the alias name; it named the shared builtin type.
- Fixed: `#line N` numbers the next line N (it was N+1), so diagnostics and `__LINE__` agree with gcc and clang, and diagnostics print the file name a `#line N "name"` gives. An error inside a template written in a `#pragma cccc comptime` block names the source file (it named `<comptime-include>`).
- Fixed: `TypeName()` returns a tag or typedef name (`Point`, `mylong`), the spelling of a plain builtin (`int`, `unsigned long`) and `NULL` for any other type. It returned the name of a variable or parameter declared with the type (`value`, `i`), or a typedef that aliased the builtin (`intmax_t` for `long`).
- Added: templates in comptime code. `@template`, `@specialize` and `@inst` work in a comptime function, a `#pragma cccc comptime` block and an `@shared` header. The comptime program has its own templates, apart from the runtime program's. They were rejected with `@template is not supported in comptime code`, and an `@inst` of a runtime template in a comptime function worked or failed (`undefined function in macro bytecode`) depending on which program instantiated it first; it is now `'twice' is not a template in comptime code`.
- Added: `InstantiateType(name, args)` and `InstantiateFunction(name, args)` instantiate a runtime template from a comptime handler (`InstantiateType("Arr", "char, 5")`) and return the instance's `Type *` or `Obj *`.
- Added: `InstantiateTypeWith(name, args, n)` and `InstantiateFunctionWith(name, args, n)` take an array of `TemplateArgument` (`TypeArg(type)`, `ValueArg(node)`) instead of text, so a computed `Type *` needs no spelling.
- Added: a file-scope call (`gen();`) sees its own file's templates, so `InstantiateType()`, `InstantiateFunction()` and `Quote("@inst(...)")` work in it, and the file's own code reuses the instances it made. They failed with `'Box' is not a template`. The instance over a type the file declares (`Point`) is the one the file's own code names, so a value passes between them.
- Fixed: in a file with a file-scope generator call, a file-scope struct, union or enum used as a template argument (`Box @(Point)`) reported `a struct declared outside a function body cannot be a template argument`.
- Fixed: `@template`, `@inst`, `Name@(...)` and `@name` attributes work inside an emit block (`#pragma cccc emit begin`), including `@test`, `@build` and `@build_target`. They reached the parser as a raw `@` (`expected an expression, found '@'`). `-c=generated` replays the lines as written.
- Added: `t.v...` expands in a declaration at file scope: an array length, an initializer list or a `_Static_assert` (`char flat[(sizeof(g.v) + ... + 0)];`). It stopped with `member pack 'v' must be expanded with '...'`.
- Added: `t.v...` expands in a struct or union body (a member's array length or initializer), and a struct or union template pattern may hold a template pack and an instance member pack together: `char b[(sizeof(Ts) + sizeof(g.v) + ...)]`. It stopped with `member pack 'v' must be expanded with '...'`.
- Fixed: `cccc -E` prints template definitions and instances in their source spelling (`@template(T)`, `@specialize(A)`, `max@(int)(40, 42)`), each on one line, so its output compiles again. It printed the internal `__cccc_template(T)` and split an `@inst` over several lines.
- Changed: a `CompileError` carries the bare message in `text` (no location, source line or caret) beside the rendered `message`.
- Fixed: a `Quote()` template can use `@inst`, so a comptime macro can call a function template or declare a template struct (`Quote("@inst(int) max($1, $2)", a, b)`). It was rejected with `expected an expression, found '@'`, and an instance made while expanding a function body was left out of the program (`undefined function: max__int`).
- Added: a function template's pattern may hold a template pack and an instance's member pack together: `f(xs + t.v ...)`, `{xs * t.v ...}` and `(xs * t.v + ...)` pair each element of `xs` with the matching member of `t`. Packs of different lengths are an error.
- Fixed: under `--testing`, a negative test whose call instantiates a template, or defines a nested function, with a recoverable error in its body (such as `no such member`) now passes instead of crashing code generation. A later use of an instance that failed reports `instantiation of 'f__int' failed earlier: <the first error>`.
- Added: `t.v...` expands the members of a template instance's pack (`@template(Ts...) struct Tuple { Ts... v; }` gives `v0`, `v1`, ...) in a call, an initializer list, a fold, `sizeof...(t.v)` and `t.v...[k]`, in any function body. `t` is any expression of the instance type and is repeated for each member. An instance whose selected specialization has no such pack, or a pattern naming packs of different lengths, is an error; a bare `t.v` reports `member pack 'v' must be expanded with '...'`.
- Added: a template pack expansion or fold may sit inside another expansion's pattern: `g(h(xs, xs...)...)` runs the inner expansion for each outer element, and `f((xs + ... + 0) * xs ...)` nests a fold. The outer pattern must name a pack outside its inner expansions; `g(h(xs...)...)` is an error.
- Added: defaulted template parameters before a parameter pack: `@template(T, U = T, Ts...)`. Arguments fill the parameters left to right, so `@inst(int)` is `U = int` with an empty pack, and filled defaults are in the instance name (`@inst(int)` and `@inst(int, int)` are one instance). In a partial specialization the pack variable may stand where the primary has defaulted parameters and then takes their arguments too.
- Added: template parameter packs. `@template(Ts...)` and `@template(T, int... Ns)` take any number of trailing arguments (no 16-argument limit), and the body expands the pack with `sizeof...(Ts)`, `Ts...[k]`, `Pattern...` (once per element, comma separated), `Ts... name` (a member or parameter per element: `name0`, `name1`, ...) and C++17 folds (`(xs + ...)`, `(init op ... op xs)`). An empty pack drops its list item and adjacent comma; `@specialize()` and `@specialize(int, char)` specialise an exact argument list.
- Added: partial template specialization: `@template(T) @specialize(T *) struct Vec {...}` covers every argument list that fits a pattern (pointers, qualifiers, constant-length arrays, function types, exact or bound constants, a repeated variable). The most specialised matching partial wins and an exact `@specialize` beats a partial; ambiguous partials are an error.
- Added: a partial specialization pattern may name an instance of a struct, union or enum template (`@specialize(Pair@(T, U))`, `const Pair@(T, U) *`) and bind an array length (`@specialize(T[N])`, `@specialize(T[N], N)`). A constant variable may appear more than once and must then agree. A pattern naming a function or typedef template instance, or `T[N + 1]`, is an error.
- Added: partial specialization of a template with a parameter pack. A pattern names its leading arguments and ends in a pack variable that takes the rest: `@template(T, Ts...) @specialize(T *, Ts...)`, `@specialize(int, Ts...)`, `@specialize(T, 0, Ms...)` for a constant pack. The partial's body expands the variable like any pack (`sizeof...(Ts)`, `Ts... name`, folds), and a pattern may name an instance of a variadic template (`@specialize(Pack@(T, Ts...))`).
- Added: constant template parameter packs of any constant type: `@template(double... Ds)`, `@template(int *... Ps)` and `@template(int (*...Fs)(int))` take floats, object pointers and function pointers, expanded and named like a single float or pointer parameter.
- Added: a partial specialization's constant variables, and its pack variable, may be floats and pointers: `@template(double D) @specialize(D, D)`, `@template(int *P) @specialize(P, P)` and `@template(double... Ds) @specialize(1.0, Ds...)`. A variable binds a parameter of the same kind (integer, floating or pointer) when it holds the value exactly, so a `float F` takes `0.5` but not `0.1`; the body reads the variable like the primary's parameter. A variable of another kind than its parameter is an error, and an instance whose constants are of another kind than a partial's pack variable falls through to the next match.
- Added: a partial specialization may use its pack variable more than once: `@specialize(Pack@(Ts...), Ts...)` matches only when both uses take the same arguments (the same length, and each element the same type or value), for type, integer, float and pointer packs and with element patterns (`Pack@(Ts *...), Ts...`). Two partials whose uses differ in shape, like `Pack@(Ts *...), Ts...` and `Pack@(Ts...), Ts...`, are ambiguous for an instance both match, such as the empty pack.
- Added: a partial specialization pattern may end in an element pattern over a type pack: `@specialize(Ts *...)` matches when every argument is a pointer and `Ts` takes the pointees, `Cell@(Ts)...` and `T, Link@(T, Ts)...` work the same way. `Ts *...` is more specialised than `Ts...`, so it wins when both match; a variable other than the pack must also be deduced by a leading item.
- Changed: a function-local type used as a template argument is named after its function: `struct_S__in_f`, then `struct_S__in_f__2` for a second `struct S` there, in declaration order, so the name no longer depends on the order of the `@inst` uses.
- Fixed: same-named structs, unions and enums from different scopes can all be template arguments: two `struct S` declared in different functions are `struct_S__in_f` and `struct_S__in_g` in instance names (a second one in the same function adds `__2`, in declaration order), and a tagged `struct P` and an untagged `typedef struct {...} P` are different instances (`struct_P`, `typedef_P`). A function instance whose arguments include a type declared inside a function is private to its file instead of being merged with another file's.
- Added: a template argument may be a checked pointer (`Vec__int_ptr_single`, `_array`, `_ntarray`; bounds are dropped), a checked array (`int_arr4_checked`, `_ntchecked`), an address-space type (`global_int_ptr`), a block (`fn_int_of_int_end_block`) or an unnamed struct, union or enum known by its typedef (`typedef_P`). Two arguments that still mangle alike but name different types are an error. `@inst(int) f v;` for a function template reports `template 'f' is a function, not a type`.
- Changed: the first built-in derive attribute (`@equals`, `@ctor`, `@to_string`, ...) in a source file loads `<cccc/derive.h>`, and `@to_json`, `@from_json` and `@json` also load `<cccc/json.h>`, and `@from_string` and `@text` load `<cccc/text.h>`, so the includes are optional. `--no-implicit-derive` restores the explicit-include requirement.
- Changed: a function template instance is shared across translation units: one copy per program, and a pointer to it compares equal everywhere. `static` on the template keeps a private copy per file. Files that define different templates producing the same instance are an error. This also fixes multi-file `-c=native` builds that redefined an instance. Objects from `-c=object` carry the instance as a weak symbol.
- Fixed: `-E` keeps `int * @single q;` on one line instead of breaking after `*`.
- Fixed: `--attr-target=msvc` prints `aligned(N)` as `__declspec(align(N))` and separates `__declspec` items with spaces. Attributes MSVC lacks are dropped, and `packed` warns.
- Changed: the structural markers `comptime`, `test`, `test_setup`, `test_teardown`, `build`, `build_target`, `template` and `specialize` take `cccc::` or no namespace; `[[gnu::test]]`, `[[clang::comptime]]` and `[[gnu::template(T)]]` are errors that name the `cccc::` spelling instead of silently becoming a test or a comptime block.
- Fixed: a file whose only cccc attribute is `test_setup` or `test_teardown` runs in test mode.
- Changed: `__has_attribute` reports `sentinel`, `alloc_size`, `malloc`, `vector_size` and `designated_init`, and `-E` prints them in GNU spelling. A built-in attribute name is never taken over by a `@comptime(attribute("name"))` handler.
- Changed: `-E` prints each attribute in its home namespace, whatever it was written in: `[[cccc::packed]]` prints `__attribute__((packed))` (also under `--emit-cccc`, which keeps only cccc's own attributes as `[[cccc::...]]`), `[[gnu::nodiscard]]` prints `[[nodiscard]]`, `[[gnu::single]]` and `[[single]]` are dropped, and an unknown name in a namespace stays `[[ns::name]]`. A list with several spellings prints one group per spelling. `--attr-target` applies to `-E` only and warns on the command line otherwise.
- Fixed: `packed` on an enum (`enum __attribute__((packed)) E`, `[[gnu::packed]]`, or after the closing brace) gives it the smallest integer type that holds every enumerator, as gcc and clang do, including in template enums and `-c=native` output; an enum with a `: type` base keeps that base.
- Fixed: `-E` prints `[[nodiscard]]` and `[[maybe_unused]]` as `__attribute__((warn_unused_result))` and `__attribute__((unused))` where it spells attributes in GNU form (below C23, or `--attr-target=gnu`), and drops `[[no_unique_address]]`, so gcc and clang no longer warn about unknown attributes.
- Fixed: `-E` drops the names of `@comptime(attribute("name"))` handlers like other cccc attributes (`[[cccc::name]]` under `--emit-cccc`) instead of printing `__attribute__((name))`.
- Added: an attribute resolves by its name in any spelling and any namespace, so `[[cccc::aligned(16)]]`, `[[gnu::single]]` and `[[clang::aligned(16)]]` work, `__x__` is accepted inside `[[...]]`, and `[[kernel]]`, `[[trusted]]`, `[[operator]]` and `[[method]]` need no `cccc::`; an unknown name in a namespace is a `-Wattributes` warning. `[[...]]` and `__attribute__((...))` share one handler, so the GNU-only attributes (`format`, `error`, `warn_unused_result`, ...) work in `[[gnu::...]]` and the standard ones in `__attribute__`. Every attribute is defined once in `src/attr_registry.c`.
- Added: the template markers have spellings without `@`: `[[cccc::template(T)]]` (or no namespace, or `__attribute__((template(T)))`), `[[cccc::specialize(T)]]`, `__template(T)`, `__specialize(T)` and `__inst(T) Name`; the marker must be the only attribute in its list. Postfix `Name@(T)` stays `@`-only.
- Changed: `__has_c_attribute` reports a known attribute in any namespace (`cccc::aligned`, `clang::aligned`, `gnu::single`), and `__has_c_attribute(aligned)` is true.
- Fixed: an attribute argument spelled like a cccc marker, as in `[[gnu::cleanup(comptime)]] int x;`, no longer turns the declaration into a comptime block and drops it.
- Added: `@template(T)` marks a struct, union or function definition as a template, and `@inst(Type, ...) Name` instantiates it as `Name__Type` in any type or expression position, at file scope or inside a function; function instances are `static`, and attributes such as `@equals` apply to each instance.
- Added: a file-scope `@inst(Type, ...) Name;` creates a template instance without using it, so its derive attributes' functions exist.
- Added: `@template(T, int N)` takes integer constant parameters, bound as constants inside the body and given as constant expressions in `@inst(int, 16) Arr`; the instance is `Arr__int__16`, a negative value is spelled with an `n` prefix, and a value that does not fit the parameter's type is an error.
- Added: `@template` on an enum or a typedef. An enum instance is `Level__char` with enumerators renamed `Level__char__HIGH`; a typedef instance is a file-scope typedef named `Ptr__int`; its declarator may follow a type name in parentheses, as in `@template(T) typedef Count (Fn)(T);`.
- Changed: an enum constant argument to a template names the instance by its enumerator (`Pick__GREEN`, the first with that value; a value with none keeps its number) and a bool argument by `true` or `false`.
- Added: `@template` parameters take defaults, `@template(T, int N = 8)` and `@template(K, V = K)`, so `@inst(int) Arr` may leave out trailing arguments; a default may name earlier parameters, and the instance is named with every argument (`Arr__int__8`) whether or not it was written.
- Added: a template instance is also spelled `Name@(Type, ...)` (arguments after the name, so nested arguments read left to right) and `@inst Name` (every parameter defaulted); `@inst(Type, ...) Name` puts the arguments before the name as `@template(...)` does.
- Added: `@template` constant parameters may be `float`, `double` or a pointer. A float argument names the instance by its shortest decimal (`Gain__1p5`, `Gain__n0p25`, `Gain__1em05`); a pointer takes a function, the address of a file-scope or `static` object, or null (`before__int__cmp_int`, `before__int__null`), and inside the body each is a `const` object. NaN, `long double`, string literals and element addresses are errors.
- Added: `@specialize(Type, ...) struct Name { ... };` gives one argument list its own hand-written definition (struct, union, enum, typedef or function) in place of the template's body. The primary template comes first, a specialization comes before the list's first `@inst`, and the body is plain C: it does not see the parameter names or the primary's attributes.
- Changed: naming a template without instantiating it, such as `Vec @inst(int) a` or a file-scope `Vec g;`, reports `'Vec' is a template; instantiate it as 'Vec@(args)' or '@inst(args) Vec'` instead of `undefined variable`.
- Changed: a repeated `@inst` of an existing instance parses each constant parameter's type once per template and builds the instance name without allocating, so a template-heavy file compiles faster and in less memory.
- Fixed: a function `@template` may have a parenthesised name (`@template(T) T (fn)(T x) {...}`), a return type written `@inst(T) Vec` or `_Atomic(T)`, or return a function pointer; each was rejected as not a definition.
- Fixed: a template struct, union or enum may carry an attribute between the keyword and the tag or after the closing brace (`@template(T) struct __attribute__((aligned(16))) F {...}`, `struct G {...} __attribute__((aligned(16)));`); the instance was left untagged and incomplete, or rejected as declaring variables. `@specialize` takes the same positions.
- Fixed: `enum __attribute__((unused)) E {...}`, `enum [[gnu::unused]] E {...}` and `enum E {...} __attribute__((unused))` are accepted in plain C.
- Changed: `aligned`, `packed`, `cleanup`, `vector_size`, `gnu_inline`, `constructor` and `destructor` are accepted in every spelling: `[[aligned(16)]]`, `[[cccc::packed]]`, `[[gnu::aligned(16)]]`, `__attribute__((__packed__))`. `[[aligned(16)]]`, `[[cccc::aligned(16)]]` and the `__aligned__` forms were silently ignored.
- Changed: the `__name__` spelling works inside `[[...]]` for `nonnull`, `returns_nonnull`, `sentinel`, `alloc_size`, `malloc`, `designated_init`, `optimize` and the checked-pointer attributes (`[[__nonnull__]]`, `[[gnu::__sentinel__]]`); each was silently ignored.
- Changed: an attribute in any vendor namespace resolves by its name (`[[clang::aligned(16)]]`, `[[acme::packed]]`), and an unknown namespaced attribute is a `-Wattributes` warning (`unknown attribute 'foo::bar' ignored`) instead of a parse error. `[[kernel]]`, `[[trusted]]`, `[[operator]]` and `[[method]]` work without the `cccc::` prefix; a bare `[[kernel]]` now runs the kernel-code check. The OpenCL address-space names (`global`, `local`, `constant`, `private`, `generic`) still need `cccc::`.
- Changed: an attribute behaves the same in `[[...]]` and `__attribute__((...))`. `[[gnu::warn_unused_result]]`, `[[gnu::format(...)]]`, `[[gnu::error("msg")]]`, `[[gnu::warning("msg")]]` and `[[gnu::unused]]` now take effect, and `__attribute__((nodiscard))`, `((kernel))`, `((trusted))`, `((operator(+)))` and `((method(T)))` are recognised; each was ignored in that spelling.

## [0.33.2] - 2026-11-09

- Fixed: deeply nested expressions no longer overflow the compiler's native stack, which crashed `cccc` built with AddressSanitizer; code generation runs on a larger stack.

## [0.33.1] - 2026-11-09

- Fixed: a member of a call result, such as `f().x`, as an asm memory operand under `--asm-passthru` is a compile error ("not addressable") instead of being passed to the host.
- Fixed: a function type-name written inline, such as `int(void)` or `void(const int)`, parses as an operand of `__builtin_types_compatible_p`, `sizeof` and casts.
- Added: comptime code reads the details of goto, break, continue and label nodes (`LabelName`, `GotoJumpKind`), inline asm (`AsmTemplate`, `AsmOperandConstraint`, `AsmOperandName`, `AsmOperandExpr`, `AsmClobberAt`, `AsmIsVolatile`, `AsmIsGoto`, `AsmGotoLabelAt` and the counts), atomics and fences (`AtomicOrder`, `AtomicFailOrder`, `AtomicIsWeak`, `CasAddr`, `CasExpected`, `CasDesired`, `FenceIsSignal`), and bit operations and checked arithmetic (`BitopOp`, `BitopWidth`, `OverflowOp`, `OverflowResultPtr`).

## [0.33.0] - 2026-11-08

- Added: comptime code reads the typed AST of a function definition: `FnBody`, `FnParamAt`, `FnLocalAt`, `GetNodeKind`, `GetNodeType`, operand accessors (`NodeLhs`, `NodeRhs`, `NodeCond`, `NodeThen`, `NodeElse`, `NodeInit`, `NodeInc`), `BlockAt`, `CallCallee`/`CallArgAt`, `NodeIntValue`/`NodeFloatValue`, `NodeVarObj`, `NodeMember`, switch and case accessors, `MacroCallName`/`MacroCallArgAt` for comptime calls not yet expanded, and `StripImplicit`.
- Changed: `NodeKind` has an `NK_*` constant for every node kind (`NK_GOTO`, `NK_LABEL`, `NK_STMT_EXPR`, `NK_ASM` and the rest).

## [0.32.1] - 2026-11-08

- Added: a struct or union `return =` assertion accepts a typedef name as the compound literal type: `return = (Pt){.x = 3, .y = 4}`.
- Changed: the type of a `return =` compound literal, `(struct TAG){...}` as well as `(TYPEDEF){...}`, and of each literal nested in it, must match the return type or the member or element it initialises; a mismatch is a compile error.
- Changed: a compound-literal `return =` on a function that does not return a struct or union is a compile error instead of a runtime "(type mismatch)" failure.
- Added: the type of a `return =` compound literal may carry `const`, `volatile`, `_Atomic` or a C23 storage-class specifier (`static`, `constexpr`, `register`, `thread_local`), before or after the type: `return = (const Pt){.x = 3, .y = 4}`.
- Changed: `restrict` or the `_Atomic(TYPE)` specifier in a `return =` compound literal type is a compile error that names it instead of a misleading "not a constant expression" error.
- Changed: a designator in a `return =` compound literal that names no member of its type is a compile error instead of an entry that is never compared.
- Changed: a call that leaves out a parameter whose `@default` names an earlier parameter reads a literal argument, or a plain local argument in a call with no side effects, directly instead of through a temporary: `box(10)` is `box(10, 10 * 2)` in `-c=native` output.
- Fixed: under `--testing=native`, a struct or union `return =` assertion is checked field by field as in the VM instead of always passing.
- Fixed: a struct `return =` assertion reads bit-field members by value and `long double` members as floating point instead of comparing the raw storage.
- Added: `return =` asserts pointers: `NULL`, `nullptr` or `0` for a null pointer field or return value, and `.field != value` (any scalar field in a compound literal) or `return != NULL` for non-null. A non-null pointer constant is a compile error.
- Changed: a struct `return =` with an ordered comparison, a malformed or too deeply nested compound literal, and `exit_code =` together with `return =` are compile errors instead of `-Wattributes` warnings that skipped the assertion.
- Fixed: under `--testing=native`, a float `return =` assertion applies its operator (`!=`, `<`, `<=`, `>`, `>=`) as the VM does instead of always testing equality.
- Changed: `[[cccc::test(return = ...)]]` takes any integer or floating constant expression, so enum names, `#define` names, casts, `sizeof` and arithmetic work, as struct field values do. An undeclared or non-constant operand is a compile error instead of a skipped assertion that always passed.
- Fixed: `return = 0xBEEF` is no longer read as a float, `return = 'A'` asserts 65 instead of 0, and `return = -1.5` asserts a float instead of the integer -1.
- Fixed: on Linux, a struct `return =` assertion on a `long double` member reads the value the test stored instead of always seeing 0.

## [0.32.0] - 2026-11-08

- Added: a parameter's `@default` can name an earlier parameter (`int box(int w, int h @default(w * 2))`; `box(10)` is `box(10, 20)`). The call stores the arguments up to the last one a default names in temporaries, left to right, so each is evaluated once; a keyed or defaulted earlier argument counts as its resolved value, and a method receiver can be named. The temporaries are plain C under `-c=native`.
- Changed: a `@default` that names its own parameter or a later one (`int f(int a @default(a))` with a global `a`) is an error instead of binding the global, and one that uses a constant declared in the parameter list (`int f(enum { A, B } v @default(B))`) is an error at the declaration instead of at every call.
- Changed: a `@default` cannot name a checked pointer parameter, and an argument for a checked pointer parameter stays in the call so its bounds are still verified.
- Changed: `long long` is a distinct type from `long`: `int f(long); int f(long long);` is a conflicting declaration, and `_Generic`, integer conversion rank and `LL`/`ULL` literals tell them apart.
- Changed: a conflicting redeclaration of an object (`int x; long x;`) and of a function, including one that conflicts with a block-scope declaration, is an error; a leading `...` (`int f(...)`) is an error before C23.
- Fixed: C23 `va_start(ap)` with one argument works, a `va_start` argument after the first one is ignored, and a `va_start` in a function that is not variadic is reported at the call.
- Fixed: a prototype after an unprototyped `()` declaration becomes the function's type, so later calls convert to its parameter types; a block-scope prototype's type applies only inside its block.
- Fixed: a call through an unprototyped declaration passes floating-point arguments with the fixed-parameter convention, and `-c=native` and `-m` print the type as `()` and cast the callee to its argument types when they differ from the prototype.
- Fixed: a K&R definition takes `float`, `char` and `short` parameters at their promoted type in `-c=native` and `-m` output, converts a `_Bool` parameter on entry in the VM, and accepts several declarators in one parameter declaration (`int a, b;`).
- Fixed: structs with the same tag from separate input files, such as a complete type from a comptime-generated function and an opaque one in a host file, are compatible instead of reporting conflicting types.
- Fixed: a diagnostic inside a macro body is reported at the invocation with an `expanded from macro` note.
- Fixed: `--watch` events for the watched directory itself are skipped, the FSEvents event list is locked, and files with the same name in different watches no longer merge into one event.
- Fixed: the `ccccl` `-c=generated` step passes `--comptime-allow=fs`, and the `make` build compiles without three warnings.

## [0.31.2] - 2026-11-06

- Fixed: a block call converts each argument to its parameter's type (`int (^b)(int)` called with `42.9` passes `42`) and reports too few or too many arguments, like a function call.
- Fixed: a `@comptime` function call with too few or too many arguments is an error.
- Fixed: `blk(.a = 1)` on a block reports "keyed arguments need a direct call to a function", `f(.a = 1)` on a `@comptime` function reports "keyed arguments do not apply to a @comptime function", and `@default` on a `@comptime` parameter reports "@default does not apply to a parameter of a @comptime function".
- Fixed: a block literal can be variadic (`^(int n, ...)`), reading its tail with `<stdarg.h>`; a block literal needs a named parameter before `...`.
- Fixed: a block literal with an explicit return type and parameters (`^double(int n) { ... }`) parses.

## [0.31.1] - 2026-11-05

- Fixed: a function built by a macro (`FunctionAddParam`), such as an `@ctor` `T_new`, accepts keyed arguments: `Win_new(.d = 2, .w = 1)`.
- Fixed: `f(.a = 3, )` reports "expected an expression" instead of "positional argument after a keyed argument", and "too few arguments" names the first parameter with neither an argument nor a default.
- Fixed: the smoke tests skip a host compiler that cannot build a program (a Homebrew llvm clang with no matching SDK), and the release workflow's hang-watchdog trap no longer fails a passing job.

## [0.31.0] - 2026-11-05

- Added: a custom attribute can sit on a parameter of a function declared at file scope (`int area(int w @default(80), int h @default(24));`). Its handler runs with an `ATTR_TARGET_PARAM` target (`AttrTargetParam`, `AttrTargetParamIndex`), and `ParamHasAttr`, `ParamAttrArg` and five more accessors read the attributes from the parameter `Type *`. A parameter's attribute is written on one declaration only and the definition inherits it. `@default` accepts a parameter, and every parameter after a defaulted one needs a default.
- Added: a call that leaves out trailing arguments takes the parameters' `@default` values (`area()` is `area(80, 24)`), and `f(.name = v)` gives an argument by parameter name, after the positional ones (`area(.h = 10)` is `area(80, 10)`). Defaults and keys apply to direct calls and method calls, not calls through function pointers; a default cannot name another parameter.
- Fixed: a checked access keeps its range check across a macro call that has not been expanded: a loop holding one is not treated as having a provable index, and a macro call in a loop condition forgets the `break`/`continue` state.

## [0.30.0] - 2026-11-04

- Changed: a checked access whose identical check already ran on every path to it skips the range check across `if`/`else` joins, in loop bodies and conditions, past `break`/`continue` and through `switch` cases, not only within one straight-line run. A kernel with branches and loops over `p[i]` goes from 7 range checks to 1 and runs 1.5x faster; the benchmark programs do not use `--checked-pointers` and are unchanged.
- Changed: a label no `goto` or asm goto names no longer stops a counted loop's index from being proven in range, or ends a run of dominated checks.
- Changed: the compile-time reflect operator is `^^name` instead of `$name`. `$` is an ordinary identifier character again outside quasi-quote templates, so `int $x;` compiles.
- Fixed: `-c=native` wrote an enumerator of `0x8000000000000000` in an enum with a 64-bit unsigned underlying type as `-9223372036854775808`, which gcc rejects; it is now written as `9223372036854775808ULL`, and a plain `LLONG_MIN` enumerator as `(-9223372036854775807LL - 1)`.
- Added: a member initializer in a struct body (`int n = 3;`) is sugar for `@default(3)` through the `@ctor` constructor; it needs `@ctor` on the struct and rejects array members and a member that also has `@default` or `@ctor_skip`.
- Fixed: a custom attribute on a tag defined with variables (`struct S { ... } @attr g;`) runs once as a type target where the tag is defined, and a typedef's attribute runs once instead of again for each variable of that type; an attribute handler's note points at the `@name` source line.
- Fixed: `calloc` overflow returns `NULL` with `ENOMEM`, a sign-extending shift and negating `INT_MIN` use unsigned arithmetic, and the NSS shims copy unaligned pointers with `memcpy`, so a UBSan build reports nothing.
- Changed: `cccc -m` over cccc's own sources is faster: the preprocessor memoizes canonical include paths, and the serializer memoizes type comparisons proven under a co-inductive assumption.

## [0.29.0] - 2026-11-01

- Changed: against 0.28.0 the benchmark programs run 1.4x faster on the geometric mean (278 ms against 396 ms; `sieve` 2.4x, `dispatch` 2.3x, `nqueens` 1.7x, none slower), and `cccc -m` over cccc's own 103 sources takes 18 s and 3.4 GB instead of 149 s and 19 GB.
- Fixed: a bit-field store at bit 63 (`long long y : 1` after 62 bits) shifted a signed value into the sign bit when the optimiser is off or a safety flag is set.
- Changed: the `-c=native` serializer skips the type definitions of a function that owns no local type, looks up the function Objs a shim needs by name instead of scanning the program for each, and resolves a type's own typedef or tag record by pointer; `cccc -m` over cccc's 103 sources takes 19 s instead of 29 s (45 s before the previous change).
- Changed: the `-c=native` serializer's rename passes (tag, tagless-typedef and enumerator collisions, and a program typedef shadowing a header one) compare a type only with the groups and records that can be the same type, and the type-comparison memo is a flat table; serializing cccc's own 103 sources with `-m` takes 29 s instead of 45 s.
- Added: VM opcodes `UBFX`, `SBFX` and `BFI` (bit-field extract and insert). A bit-field read, `(x >> 8) & 0xff` and `(x << 44) >> 52` are one extract opcode, and a bit-field write is one insert opcode instead of four to six (`minilua` runs Lua programs 2-3% faster). They are not used under any flag that checks or instruments the access.
- Changed: the VM bytecode clean-up turns an immediate op that leaves its operand unchanged (`ADDI3`, `ORI3`, `XORI3`, `SHLI3`, `SHRI3`, `USHRI3` by 0, `ANDI3` by -1, `MULI3` by 1) into a `MOV3`, and `ANDI3` / `MULI3` by 0 into a `MOV3` from the zero register.
- Fixed: `NEG3` of the most negative `long long` and a register shift by a count of 64 or more, or a negative count, no longer invoke undefined behaviour in the VM host; the count is taken modulo 64.
- Changed: the VM bytecode clean-up knows a logical not (`NOT3`) is 0 or 1, a divide by a positive value and a bitwise not stay within their operand's range, and fuses a negation with the wrap after it into `SUBSX3` / `SUBZX3` from the zero register, so none of them emit a separate `SX4` / `ZX4`.
- Changed: the VM bytecode clean-up knows an unsigned shift right, divide or remainder of a value already known non-negative stays within the source's range, so converting the result back to `unsigned` no longer emits a `ZX4` after `USHRI3`, `USHR3`, `UDIV3` or `UMOD3`.
- Changed: the VM bytecode clean-up knows a halfword load (`LDR_H`, `LDR_LOCAL_H`, `LDR_INDEX_H`) is already sign-extended, so widening a `short` to `int` or `long` no longer emits an `SX2` / `SX4` after it.
- Changed: a load of an `unsigned char`, `_Bool` or `unsigned` is one zero-extending VM opcode instead of a sign-extending load followed by `ZX1` / `ZX4`: new opcodes `LDR_UB`, `LDR_UW`, `LDR_LOCAL_UB`, `LDR_LOCAL_UW`, `LDR_INDEX_UB` and `LDR_INDEX_UW`.
- Changed: the VM bytecode clean-up drops the sign or zero extension after a 32-bit `int` / `unsigned` operation whose upper half nothing reads (a 4-byte store, another extension, another 32-bit operation), and fuses the extension that remains into the operation: new opcodes `ADDSX3`, `ADDZX3`, `SUBSX3`, `SUBZX3`, `MULSX3`, `MULZX3`, `ADDISX3`, `ADDIZX3`, `MULISX3`, `MULIZX3`, `SHLISX3` and `SHLIZX3`.
- Added: VM opcodes `ORI3` and `XORI3` (OR or XOR by an immediate), so `x | 0xf0` and `x ^ 0xff` are one instruction instead of a `LI3` and an `OR3` / `XOR3`.
- Changed: a compare against a constant beyond 24 bits (a loop bound of `10000000`, `x != 0xFFFFFFFF`) tested by the branch right after it is one compare-and-branch opcode with a 56-bit immediate (`BLTW3`, `BNEW3`, ... 10 in all).
- Fixed: the clean-up pass checked the bytecode of a function only when it had rewritten something other than a branch fusion; a function changed only by fusion is now checked too.
- Changed: the VM bytecode clean-up narrows a loop counter's interval back to its bounds after widening it around the loop, so a test inside `for (i = 0; i < 5; i++)` that the bounds decide (`i < 10`) is folded.
- Added: VM compare-and-branch opcodes (`BEQ3`, `BLT3`, `BGEI3`, ... 16 in all): an integer compare tested by a branch is one instruction instead of a compare and a `JZ3` / `JNZ3`.
- Fixed: `--vm-profile` printed no report when the program called `exit()`; the report is written after the `atexit` handlers and destructors run (`_Exit()`, `quick_exit()` and `abort()` still end the run without one).
- Changed: the VM bytecode clean-up folds a comparison whose operand intervals decide it, folds or removes a branch on a known value, and deletes code no path reaches.
- Fixed: a `return` built by a macro or template (`@from_string` on an enum returning `-1LL`) is converted to the function's integer return type, so callers see a value normalised to it.
- Changed: the VM bytecode clean-up folds a constant that one operation reads into that operation (`LI3 t, c; SLT3 d, a, t` becomes `SLTI3 d, a, c`, a `switch`'s comparisons and a pointer stepped back by a constant), and a call reads only the argument and saved registers, so a temporary or result copy nothing reads afterwards is removed.
- Changed: the operand of an immediate-form operation may be any constant expression, not only a literal (`x & (1 + 2)`, `x < -(1 << 4)`).
- Changed: the VM bytecode clean-up keeps no sign or zero extension after a direct call to a function whose declared return type is `int`, `unsigned`, `short`, `char` or `_Bool` (`int p = partition(lo, hi)`), since the callee returns the value normalised.
- Fixed: a tail call `return g(x);` of a wider value to a `char`-, `short`- or `int`-sized enum return type skipped the narrowing, so the caller saw the wider value.
- Changed: a `for` or `while` loop with a small scalar condition tests it at the bottom and branches back into the body, so each iteration runs one branch instead of a test and a `JMP`.
- Fixed: a `float`, `double` or `_Complex` value used as a truth value (`if (d)`, `!d`, `d && x`, `(_Bool)d`, a `_Bool` initializer or store) tested the wrong register or truncated to an integer; it is now true when nonzero, NaN included, in the VM, in constant expressions and under `-c=native`. New VM opcodes `FNZ3` and `FNZ3_F32`.
- Added: VM opcodes `SHLI3`, `SHRI3`, `USHRI3` and `ANDI3` (shift or AND by an immediate); a multiplication by a constant outside the `int` range also takes an immediate (`dispatch.c` runs ~6% fewer VM ops).
- Changed: `&&`, `||` and `!` in an `if`, loop or `?:` condition jump straight to the branch targets instead of building a 0/1 value and testing it again (`mandelbrot.c` runs ~12% fewer VM ops, `nqueens.c` ~11%).
- Changed: loop locals are promoted to registers in a function whose loop is a backward `goto` or a computed-goto dispatcher (`dispatch.c` runs ~25% faster).
- Changed: the VM bytecode clean-up replaces an operation on known constants by its result when it fits in place, turns `x + 0`, `x * 1` and `x & -1` into copies, a constant-index `MULADDI3` into `ADDI3`, and reads a register loaded with 0 as the zero register.
- Added: build API `AddSystemInclude`, `AddFrameworkPath` and `UseSystemHeaders` (`CcccExecutable` and `CcccObject` only).
- Added: the `ouroboros` build target builds cccc with `cccc -c=native` and runs the result's `--version`.
- Added: Lua ports of the benchmark programs in `tests/benchmarks/lua/` and a `lua` column in `tools/bench.py`.
- Changed: `tools/bench.py` compares against `gcc -O0` and `-O2`; the `bench_compare*` build targets run the release binary.
- Fixed: a command-line `-i DIR` default reached a `CcccExecutable` as `-isystem DIR`, which `cccc` read as `-i system`.
- Fixed: `ExcludeSource` had no effect on a `CcccExecutable` target.
- Fixed: `-c=native` of cccc's own sources failed with a duplicate `__cccc_native_strtol` runtime.
- Added: Linux `O_PATH` in `<fcntl.h>` and `syscall()` in `<unistd.h>` (declared and registered under `__linux__`; comptime class `exec`).
- Fixed: `<sys/time.h>` now makes `fd_set` and the `FD_*` macros visible.
- Fixed: an `#include_next` that finds no further copy of a standard header uses the bundled one, so glibc's `<limits.h>` works under `--use-system-headers` on Linux.
- Fixed: `__restrict` and `__restrict__` are accepted inside an array parameter's brackets (`int a[__restrict 4]`).
- Added: the GNU predefined identifier `__PRETTY_FUNCTION__`.
- Changed: the `ouroboros` target uses the system headers on Linux, as on macOS.
- Changed: `Type`, `Node`, `Obj` and `Token` keep their rarely used fields in lazily allocated groups, so they shrink from 456, 808, 752 and 176 bytes to 128, 168, 120 and 96, and the front end recycles the tokens the preprocessor drops; compiling cccc's own sources needs far less memory.
- Fixed: a `case` label keeps all 64 bits, and an unsigned 64-bit `switch` is ordered as unsigned, so two labels beyond 32 bits no longer collide.
- Fixed: a bound operator under `-c=native` evaluates its left operand first when an operand has side effects, where the host compiler may have evaluated them right to left.
- Fixed: an uninitialized bit-field no longer drops the later members of a static initializer.
- Fixed: `-c=object` leaves a static initializer's address of an undefined function to the linker.
- Fixed: `--sandbox` on Linux refuses a raw `syscall()` that opens a socket through `io_uring`, an x32-ABI number or a foreign-architecture syscall.
- Fixed: the `--watch` inotify thread no longer blocks in `read()` after an interrupted `select()`, which deadlocked the next `dmon_watch()`.
- Fixed: `-c=native` on Linux undefines glibc's member-alias macros (`sa_handler`, `si_status`) before the type definitions, and keeps a prototype written in an input file (`mremap`, `fallocate`, `splice`).

## [0.28.0] - 2026-10-29

- Added: the VM fuses `*(base + idx*k + c)` into one indexed load or store opcode, and `x + a*b`, `a*K` and floating-point `c + a*b` into multiply-add opcodes. Fusion is off under any pointer, type, overflow, uninitialised-read or instrumentation check.
- Added: a function with loops keeps up to four integer and four floating-point locals used inside a loop in callee-saved registers, and reads them directly as instruction operands. A local whose address is taken, that a nested function captures, or that has a `cleanup` attribute, and every local of a function that calls `setjmp`, stay in memory. `setjmp` saves these registers in the `jmp_buf` and `longjmp` restores them.
- Added: an always-on constant folding, immediate-operand, copy-propagation, dead-definition and redundant-extension pass over each function's bytecode. `x++` and `x op= y` on a plain variable lower to `x = x op y`. Extension facts carry across branches, switch tables and computed gotos; functions with `setjmp`, computed goto or `cleanup` variables get the same clean-up. All of it is off under the flags that check or instrument locals, and under an explicit `-g`.
- Added: an extern data object defined by a `-l` library binds through `dlsym`.
- Added: pre-C23 `-Wpedantic` names each for-init declarator and warns on a tag declared there.
- Added: `-c=native` stores a pointer in a union or packed slot of a wide-`_BitInt` bit-field aggregate from a startup constructor.
- Fixed: postfix `++` and `--` on a `_Bool` yield the old value.
- Fixed: the wide `printf` family copies the format's terminating NUL.
- Fixed: `make` rebuilds `./cccc` after an edit to `src/core/ops.c` or a `src` header.
- Fixed: `test_msan` no longer reports libffi's uninstrumented return, host-call out-parameters or callback arguments as uninitialised.

## [0.27.0] - 2026-10-28

- Fixed: a `longjmp` out of a guest callback (a `qsort`/`bsearch`/`tsearch` comparator, a `glob`/`scandir`/`fts` callback, an obstack handler) leaves the native frames and lands in the `setjmp` frame, as in compiled C.
- Fixed: `strtol`, `strtoll`, `strtoul` and `strtoull` accept the C23 `0b` prefix under `--use-system-headers -c=native`.
- Added: the VM implements every remaining `__*_chk` entry point glibc 2.39's fortified headers reference: wide-character (`__wmemcpy_chk`, `__wcscpy_chk`, `__swprintf_chk`, ...), `__poll_chk`, `__ppoll_chk`, `__syslog_chk`, `__asprintf_chk`, `__dprintf_chk`, `__realpath_chk`, `__mbstowcs_chk`, `__wctomb_chk`, `__getgroups_chk`, `__readlinkat_chk` and the rest. A failed size check aborts (exit 134). Only the obstack pair is left out.
- Added: libc functions the fortified headers reach, as VM natives: `strlcpy`, `strlcat`, `dprintf`, `vdprintf`, `readlinkat`, `getdomainname`, `getwd`, `ptsname_r`, `wmemcpy`, `wmemmove`, `wmemset`, `wcpcpy`, `wcpncpy`, `wcslcpy`, `wcslcat`, `fgetws`, `mbsnrtowcs`, `wcsnrtombs` and the wide printf family; on Linux also `explicit_bzero`, `fgets_unlocked`, `fread_unlocked`, `wmempcpy` and `fgetws_unlocked`.
- Added: the library bounds table covers the new byte-counted entry points.
- Added: a row of a row pointer (`p[0]`, `*p`, `p[0][1]`) passed to a checked parameter is verified against the row's extent, also when `p` is checked-rooted on only some paths.
- Added: a count written inside a used value is rechecked when `&&`, `||`, `?:` or `,` sequences it before a call that ends tracking (`if ((s.n = 8) && fill(&s))`), outside a loop.
- Added: a count written earlier in a nested statement than the call that ends tracking is rechecked (`if ((s.n = 8)) { fill(&s); }`, `if (c) { s.n = 8; } else { fill(&s); }`), unless a loop contains both.

## [0.26.0] - 2026-10-27

- Added: `__builtin___memcpy_chk`, `__builtin___snprintf_chk` and the rest of the `__builtin___*_chk` family, with `__has_builtin` support. Apple's SDK now routes its fortified `memcpy`/`strcpy`/`snprintf` calls to them, so `-D_FORTIFY_SOURCE=0` is not needed to compile programs against it. A size check that fails aborts with `*** buffer overflow detected ***` (exit 134).
- Added: the VM implements glibc's `__memcpy_chk`, `__read_chk`, `__snprintf_chk`, `__fgets_chk`, `__recv_chk` and related entry points, and the library bounds table covers them, so fortified glibc headers (`-O1 -D_FORTIFY_SOURCE=2`) work under `--checked-pointers`.
- Added: `-O1` and above define `__OPTIMIZE__`.
- Added: `__typeof` is accepted as a spelling of `typeof` (glibc's `<sys/cdefs.h>`).
- Added: library bounds for `strncpy`, `stpncpy`, `strlcpy` and `strlcat` (destination).
- Fixed: `__builtin_memcpy`, `__builtin_memset` and `__builtin_memmove` are bounds-checked under `--checked-pointers`.
- Added: a checked flexible array member takes `byte_count(n)`, `bounds(lo, hi)` and `bounds(unknown)` as well as `count(n)`, in `[[cccc::...]]` or `__attribute__((...))` spelling.
- Fixed: a bit-field store into an `_Nt_checked` terminator slot traps when the value truncated to the field width is non-zero (`b[n].f = 1`).
- Added: an unchecked local assigned from a plain array (`int *q = buf;`) carries the array's extent into checked targets (`s.p = q`, `sink(q, n)`, `return q`); accesses through the local stay unchecked.
- Added: `&buf[i]`, a row of a multidimensional plain array (`m[i]`, bounded by the array it indexes) and the last member of a complete struct object (`s.data`) are plain-array sources for checked targets.
- Added: a member array of an element of an array of structs or unions (`arr[k].data`, bounded by the member, empty when an index is outside the array it indexes) and a union's array member on a complete object (`u.a`) are plain-array sources for checked targets.
- Added: a count written inside a value that is used (`if ((s.n = f()))`, `x = (s.n = 8)`, `return s.n = 8`) is rechecked against the pointer's source range and keeps its value.
- Added: a count written after other statements, in a nested `if`/loop, or through a local pointer to the struct is checked against the source range the checked pointer was stored from (`s.p = small; log(); s.n = 8;` traps at the write).
- Added: any dimension of a variable-length checked array may vary (`_Checked[3][n]`, `_Checked[m][n]`), as a local, a parameter or behind a row pointer; each is checked against its own length.
- Fixed: a function parameter whose pointee is variable-length (`int (*a)[n]`, `int a[][n]`) no longer crashes the compiler when subscripted; its lengths are evaluated once on entry.
- Fixed: `-c=native` spells a parameter whose pointee is variable-length (`int (*a)[n]`, `int a[][n]`): `[*]` in prototypes, the parameter names in the definition, and `void *` at call sites.
- Added: `[*]` (unspecified extent) is accepted in a prototype's parameters and rejected in a definition.
- Fixed: `-c=native` evaluates a parameter extent with side effects (`int (*a)[g()]`) once per call, as the VM does.
- Fixed: `-c=native` declares a checked pointer to a variable-length row (`int (*p)[n] = a;`) before its bounds are used.
- Fixed: a call is bounds-checked when a bound names a struct, union or floating parameter, for both an argument bound and a checked-return call.
- Fixed: a call is bounds-checked when a checked pointer argument that another parameter's bound names has side effects, or comes before the pointer that names it (`sink(pk, small)` with `count(*p)`).
- Added: a call to a function with a checked return type carries the declared return bounds, with the call's arguments substituted. A dereference, a propagated local, a checked assignment, an annotated argument, a checked return and a `dynamic` cast all accept it. A `return` is verified against the parameters' values at entry.
- Changed: a bound on a function's return type that names an undeclared identifier is an error at the declaration, in every mode.
- Changed: a checked region rejects a plain array declaration or array compound literal; write `_Checked[N]`/`_Nt_checked[N]`. Array typedefs from headers (`jmp_buf`) are exempt.
- Added: checked flexible array members, `int data _Checked[] [[cccc::count(n)]];` (also `_Nt_checked[]`), bounds-checked against a sibling field.
- Added: `_Checked`/`_Nt_checked` in an abstract declarator, so a compound literal such as `(int _Checked[4]){1, 2, 3, 4}` is a bounds-checked array.
- Fixed: `char s _Nt_checked[] = "hi"` takes its extent from the string initializer instead of failing with "must declare at least 1 element".
- Added: variable-length checked arrays (`int a _Checked[n]`, `_Nt_checked[n]`, and `_Checked[n]` parameters). A local is checked against the length computed at its declaration; a parameter is `count(n)`. Only the outermost dimension may be variable.
- Fixed: under the VM heap, `realloc`, `calloc`, `reallocarray`, `aligned_alloc`, `posix_memalign` and `free_sized` no longer lose an earlier argument when a later one contains a call (`realloc(p, n * f())` aborted).
- Added: `@deserialize` publishes `int T_deserialize_into(T *out, const void *buf, unsigned long len)`, a bounds-checked read that returns nonzero on a malformed buffer and leaves `*out` untouched.
- Added: `@serialize` and `@deserialize` write and read the content of `@owned` members after the fixed bytes. `@serialize` also publishes `T_serialize_size`, and `@deserialize` publishes `T_deserialize_read`. Structs without `@owned` members serialize as before.
- Fixed: `@serialize`, `@deserialize`, `@equals`, `@hash`, `@compare`, `@to_json`, `@from_json`, `@dump`, `@to_string` and `@from_string` handle an `@owned` member whose pointee struct is declared later (single object or `@owned("n")` array), stepping through it with `T_clone_size`.
- Added: `@from_string` on a struct publishes `int T_from_string(T *out, const char *s)`, which reads the text `@to_string` writes. It needs `#include <cccc/text.h>`; `*out` is written only on success.
- Changed: `@dump` and `@to_string` escape `"`, `\` and control bytes in strings and print a `long double` with 21 significant digits, so the text reads back exactly.
- Added: bundle attributes `@json`, `@text`, `@binary`, `@lifecycle`, `@hashable` and `@ordered`, each a pair of existing derives with one optional prefix.
- Fixed: the "expected unique generated function name" error names the attribute and its location.
- Changed: `@enum_to_string` and `@enum_from_string` are now `@to_string` and `@from_string`; the old names are an undefined-attribute error. Enum behaviour is unchanged, and both take an optional name prefix.
- Added: `@to_string` on a struct publishes `size_t T_to_string(const T *self, char *buf, size_t cap)`, writing the `@dump` text into a buffer (snprintf-style return). `@to_string_skip` leaves a member out of it; `@dump_skip` does too.
- Added: a checked return type is verified at `return`. The value must root in a checked pointer or a local that inherits its bounds, and its bounds must imply the declared ones, which may name parameters.
- Added: a `dynamic` bounds cast, a checked assignment and an annotated call argument accept a local that inherits its bounds (propagated from a checked pointer) as the source. A `dynamic` cast from a local whose bounds are known on only some paths is a compile error.
- Fixed: a `#pragma cccc checked`/`unchecked` `end` must name the same keyword as its `begin`.
- Added: `-Wchecked-regions`. Checked-region violations stay errors by default; `-Wno-error=checked-regions` or `#pragma GCC diagnostic warning "-Wchecked-regions"` turns them into warnings so a codebase can migrate piece by piece. `-Wno-checked-regions` does not silence them.
- Added: `-Wchecked-calls` (opt-in) and `[[cccc::trusted]]`. A checked region reports a call to a prototype with unchecked pointers and a checked pointer passed to a raw parameter; header declarations and trusted prototypes are exempt.

## [0.25.1] - 2026-10-25

- Fixed: `--overflow-checks` traps signed overflow at the width of the
  operation's type, so `INT_MAX + 1`, `INT_MIN / -1`, `x++` and signed
  `_BitInt(N)` of 64 bits or fewer report `INTEGER OVERFLOW`. Unary `-` is
  checked too, including `-LLONG_MIN`. See `docs/safety-overflow.md`.
- Fixed: results of `+ - * <<` and unary `-` and `~` on 32-bit `int`,
  `unsigned` and enums are wrapped to their width, so widening casts,
  conversion to float and `>>` no longer read stale high bits. `~` on a
  `_Complex` value is the conjugate.

## [0.25.0] - 2026-10-25

- Added: `[[cccc::operator(...)]]` binds `& | ^ << >>` and the unary `- + ~ !`
  for struct and union operands, `++` and `--` use the `T + int` and
  `T - int` functions, and `[[cccc::operator([])]]` binds `a[i]`. Compound
  `*=`, `/=` and `%=` on structs call the bound function. See
  `docs/operators.md`.
- Fixed: a pointer operand to `* / % & | ^ << >>` or unary `+ - ~`, and a
  floating-point or `_Complex` operand to `% & | ^ << >>` or unary `~`, is a
  located `invalid operands` error at parse time instead of compiling or
  failing late in code generation. `~z` on a `_Complex` value is rejected.

## [0.24.0] - 2026-10-24

- Added: `<=>` binds a function as a three-way comparison, and `a <=> b` is an
  expression between shift and relational: struct and union operands call the
  bound function, integers, floats and pointers give -1, 0 or 1. See
  `docs/operators.md`.
- Added: `@compare` binds `T_compare` as `<=>` for `(T, T)`, so `a < b`,
  `a <= b`, `a > b` and `a >= b` work on the struct. See
  `docs/derive-equality.md`.

## [0.23.0] - 2026-10-24

- Added: an operator written in a struct or union body is a function named
  `T_operator_<name>`. See `docs/operators.md`.
- Added: `_Static_assert` in a struct or union body.
- Added: `-c=native` copies a multi-dimensional variable-length array into a
  task.
- Added: `@equals` binds `T_equals` as `==` for `(T, T)`, and an unbound
  `a != b` is `!(a == b)`. See `docs/derive-equality.md`.
- Changed: operator and method lookup is indexed by the aggregate type.
- Fixed: comparing two structs or unions with no bound operator compiled and
  returned an arbitrary value; it is now `invalid operands to ==`.

## [0.22.1] - 2026-10-24

- Added: a function written in a struct or union body is a method named
  `T_f`, hoisted to file scope. See `docs/methods.md`.
- Changed: `s.f` naming a method without calling it is an error that says so.
- Fixed: a `static inline` function reached only through method or operator
  syntax was never emitted.

## [0.22.0] - 2026-10-24

- Added: `[[cccc::operator(sym)]]` binds `+ - * / %` and `== != < <= > >=` to
  a function for struct and union operands; `a op= b` uses the binary
  operator. See `docs/operators.md`.
- Added: `[[cccc::method(T)]]` and `[[cccc::method(T, name)]]` make a free
  function callable as `s.f(x)` and `p->f(x)`. See `docs/methods.md`.
- Fixed: an rvalue operand passed to a pointer parameter of an operator
  function is copied into a temporary. `mk() == b` compiled in the VM but
  failed under `-c=native`.

## [0.21.3] - 2026-10-23

- Changed: under `-c=native`, `-m` and `-c=generated`, `task` queues its block
  for the team instead of running it where it is met. Queued tasks run at a
  barrier, at `taskwait`, at the end of a `taskgroup`, at the end of a
  `parallel` region and on idle threads. `if`, `final`, `priority` and
  `depend` are honoured, and `omp_in_final()` is added. The VM still runs
  tasks in order.
- Changed: `depend(depobj: ...)` and the `iterator` modifier of `depend` are
  compile errors.
- Changed: under `-c=native`, a task can have its own copy of a
  one-dimensional variable-length array; a multi-dimensional one must be named
  in `shared`.
- Fixed: under `-c=native`, a nested function's local declared with an
  enclosing function's variable-length array type (`typeof` or a typedef) is
  emitted with its length instead of as `int x[]`.
- Fixed: under `-c=native`, a `parallel` region could hang when a smaller team
  ran between larger ones, because an idle pool thread read the finished
  team's size from a stack frame that had returned.

## [0.21.2] - 2026-10-23

- Added: `omp atomic` takes a memory order (`relaxed`, `acquire`, `release`,
  `acq_rel`, `seq_cst`) and `hint()`, plus the `compare`, `fail` and `weak`
  clauses and `capture` blocks. `-c=native` emits the order.
- Added: `atomic_compare_exchange_strong_explicit` and
  `atomic_compare_exchange_weak_explicit`.
- Changed: the `<stdatomic.h>` `_explicit` operations and weak compare-exchange
  pass a constant order and the weak flag to `-c=native` and `-m`; the VM stays
  sequentially consistent.
- Changed: under `-c=native`, `__atomic_fetch_*`, `__atomic_*_fetch` and the
  `<stdatomic.h>` fetch operations emit the single host builtin (one `ldadd` on
  arm64) for 1/2/4/8-byte integers and pointer add/sub, instead of a
  compare-exchange loop.
- Fixed: `atomic_fetch_add` and `atomic_fetch_sub` on an `_Atomic` pointer
  return the old pointer rather than a truncated `int`, and
  `__atomic_fetch_add` on an `int **` compiles under `-c=native`.

- Fixed: under `-c=native`, a `parallel` region inside a `task` gives the
  variables it uses the task's `firstprivate` copies instead of sharing the
  originals.
- Fixed: `-c=native`, `-m` and `-c=generated` emit a `goto` for a `break` or
  `continue` whose loop or switch is not the innermost one around it, instead of
  a keyword that bound to the wrong construct.
- Added: `-fopenmp` supports doacross loops: `ordered(n)` with
  `depend(sink: ...)`, `depend(source)` and the `doacross` spelling. Under
  `-c=native` a sink waits for the iteration it names.
- Added: `-Wopenmp` (on by default) for a `sink` that waits on the current or a
  later iteration, or on one the loop never runs; the sink is ignored.
- Fixed: under `-c=native`, `continue` in the body of `for` and `parallel for`
  is accepted instead of being a stray `continue`.
- Fixed: under `-c=native`, a doacross loop with `schedule(guided)` keeps one
  counter per chunk instead of one per iteration, and a `sink` waiting on a
  slow iteration sleeps instead of spinning.
- Changed: `break` out of the loop of `for` and `parallel for` is an error in
  the VM and under `-c=native`.

## [0.21.1] - 2026-10-23

- Fixed: under `-c=native`, `num_threads` and `if` expressions may use variables
  that `default(none)` on the same directive does not list.
- Changed: under `-c=native`, `sections` and `parallel sections` hand out one
  section at a time, so a free thread takes the next unclaimed block.

## [0.21.0] - 2026-10-23

- Added: `-fopenmp` runs `task`, `taskwait`, `taskgroup`, `taskyield`,
  `sections` and `parallel sections`. A task runs where it is met and works on
  its own copy of the locals it uses; native `sections` are split across the
  team.
- Added: `threadprivate`, `copyin` and `linear` (on `for`, `parallel for` and
  `simd`).
- Changed: `default(none)` is enforced, and `default` on a plain `omp for` is
  an error.
- Fixed: under `-c=native`, `firstprivate` with `lastprivate` on one variable
  could start a thread from the value another thread had written back.

## [0.20.1] - 2026-10-22

- Changed: a checked-pointer bound on a prototype, typedef, function pointer
  or struct member parameter is resolved where it is declared. A bound naming
  an undeclared identifier, or a global declared after the declaration, is an
  error there in every mode, instead of at the first call under
  `--checked-pointers`.
- Fixed: a checked-pointer bound on an unnamed prototype parameter, such as
  `void f(int *[[cccc::array, cccc::count(n)]], int n);`, is resolved and
  enforced at calls.

## [0.20.0] - 2026-10-22

- Changed: the guides in `docs/` are lowercase-kebab pages of about 100–400
  lines. The large topics (macros, safety, testing, attributes, build, derive,
  debugger, headers) are a hub page plus `<topic>-*.md` sub-pages, and
  `docs/README.md` indexes them all. `docs/getting-started.md` and
  `docs/features.md` are new. `testing.md` replaces `TEST_MODE.md`, `build.md`
  replaces `BUILD_MODE.md` and `install.md` replaces `BUILD.md`.
- Changed: the README is generated from the docs index, getting-started,
  features and tested examples in `examples/readme/`.
- Fixed: a comptime function pointer that comptime code stores in a global,
  static, struct member or array element stays valid across debugger `reload`,
  `fix` and `--watch` expansions.
- Fixed: a debugger `reload` or `--watch` save no longer leaks the parser scopes
  of a rebuilt comptime program, a refused parse or the comptime code it
  generates.

## [0.19.5] - 2026-10-22

- Added: debugger `reload` and `fix` expand calls to comptime functions in a
  live session, including from `--watch`. A reload also accepts changed or new
  comptime functions and variables: matching variables and statics keep their
  values, and the file's functions that call comptime code expand again.
  File-scope comptime calls in the reloaded file run again, and the
  functions they generate are redefined.
- Fixed: a `fix` or `reload` whose source ends inside a call's arguments is
  reported as an error instead of exiting the process.

## [0.19.4] - 2026-10-22

- Fixed: mutex and condition handles a guest never destroys are freed at
  exit, so threaded programs are clean under valgrind and `leaks`.
- Fixed: comptime `malloc`/`calloc`/`realloc` use the VM heap under `-V`
  (a `strcpy` into the result no longer faults).
- Tests: leak skips lifted from the pthread and comptime tests.

## [0.19.3] - 2026-10-21

- Fixed: the compiler frees its exit-time state (include and framework
  paths, serialize tables, file-scope asm and comptime records, the builder
  root), so a run is clean under valgrind and `leaks`.
- Fixed: assigning an anonymous aggregate to itself no longer overlaps its
  own copy.
- Added: `--test-run` runs `cccc_launch` in the VM smoke phase.
- Tests: `test_leaks` target runs every suite and loose test under `leaks`
  (macOS) or valgrind (Linux); comptime native smoke checks ported to loose
  tests and `tests/smoke` scripts; `test_suite_c23` runs under `-c=native`.

## [0.19.2] - 2026-10-20

- Fixed: threaded programs reclaim `alloca`/VLA storage at block and frame
  exit (reclamation previously stopped once any thread was created). Each
  thread reclaims only its own storage, and a thread ending through
  `pthread_exit`/`thrd_exit` has its outstanding storage reclaimed.
- Fixed: `__builtin_object_size` and `__builtin_dynamic_object_size` types
  1 and 3 bound the answer by the member the pointer names (`p->buf`,
  `&p->in.x`, `&p->buf[i]`, `p->buf + k`), matching gcc/clang; a struct's
  last array member counts as flexible. Array members that decay without
  `&` fold statically.
- Tests: thread-interleaving suite covering `_Thread_local`, `tss` and
  thread identity across `thrd_sleep`, mutex, condition-variable and join
  hand-offs.

## [0.19.1] - 2026-10-19

- Fixed: `<string.h>` declares size arguments and the `strlen`/`strspn`/
  `strcspn`/`strxfrm` returns as `size_t` (was `long`).
- Fixed: `-c=native` supplies the C23 `<math.h>` functions host libms lack
  (`exp10`, the pi-scaled trig family, `fmaximum`/`fminimum` family,
  `totalorder`, `canonicalize`, payload functions, `llogb`, `fromfp` family)
  and `memset_explicit`, `memalignment`, `free_sized` and
  `free_aligned_sized`, running the same code as the VM.
- Fixed: `-c=native` renames block-scope typedefs, tags and enumerators that
  reuse a name visible at the top of their function.
- Fixed: `-c=native` gives a called `gnu_inline` body a weak out-of-line
  definition, and a later non-inline definition replaces an earlier
  `gnu_inline` one.
- Fixed: a program's own definition of a library function (`fabs`) wins over
  the host builtin under `-c=native`.
- Fixed: user macros no longer rewrite `-c=native` output after the include
  replay (`#define int long long`).
- Fixed: `-c=native` finds the host headers when an `-I` names CCCC's include
  directory, no longer replays `#warning`, and passes `-w` to the host
  compiler.

## [0.19.0] - 2026-10-19

- Added: `-c=native` and `-m` enforce `--checked-pointers` (and
  `#pragma cccc config(checked_pointers)`) in the C they emit. A violation
  prints the VM's banner and exits with status 255. See `docs/SAFETY.md`.
- Changed: `-c=native` and `-m` no longer warn that `--checked-pointers` is
  ignored. `-c=generated` still drops it.

## [0.18.0] - 2026-10-19

- Added: `@ctor("prefix")` names the constructor `prefix_T_new`.
- Added: `@default(expr)` on a struct member gives `@ctor`'s `T_new` that value
  instead of a parameter. See `docs/DERIVE.md`.
- Changed: `@generate_getters`, `@generate_setters`, `@generate_accessors` and
  `@generate_constructor` are `@getters`, `@setters`, `@accessors` and `@ctor`;
  the constructor is `T_new` (was `T_create`); `@constructor_skip` is
  `@ctor_skip`. The old names warn as unknown attributes.
- Removed: `@builder`, `@builder_default` and `@builder_required`. `@ctor` with
  `@default` covers them.
- Fixed: a custom attribute named like a C keyword (`@default`) reached its
  handler as an unknown attribute.
- Added: `CopyNode` copies labels, `goto`, `switch`/`case`, local declarations,
  compound assignments, struct-returning calls and checked-pointer accesses.
  Each copy has its own labels and locals. `static` locals and checked-pointer
  declarations are still refused.
- Added: `CopyNode` copies `cleanup` variables and variable-length arrays; each
  copy runs its own handler and has its own size.
- Fixed: a `CopyNode` copy that only reads an enclosing variable-length array
  read an uninitialised size.

## [0.17.2] - 2026-10-18

- Added: `CopyNode(n)` deep-copies an expression or simple statement so a macro
  can link it into a second list.
- Fixed: `Block`, `BlockAddStmt`, `NodeList`, compound-literal and call
  arguments, `Quote` list splices and macro results that are statements reject
  a node another list already holds, instead of rewriting the earlier list.
  See `docs/COMPTIME_POLICY.md`.

## [0.17.1] - 2026-10-18

- Fixed: compiler builtins that link nodes (`Block`, `NodeList`, `BlockAddStmt`,
  `LoopSetBody`, `SwitchAddCase`, `SwitchSetDefault`, compound-literal and call
  arguments, `StructAddField`, `Quote` statement placeholders) reject a node
  that would contain itself or repeat in one list, instead of crashing or
  hanging the compiler. `Block` and call arguments end their `next` chain.
  See `docs/COMPTIME_POLICY.md`.

## [0.17.0] - 2026-10-18

- Changed: compiler builtins check their string, string-array, out-pointer and
  buffer arguments against VM memory, including when called through a function
  pointer. `Quote`/`QuoteLazy` check each `$N` argument is a `Node *` handle
  and that the template gets as many arguments as it references;
  `MacroErrorAt`/`MacroWarningAt` format with the comptime `printf` rules.
  `$N` inside string literals, character literals and comments is not a
  placeholder. See `docs/COMPTIME_POLICY.md`.
- Fixed: a file-scope macro's string arguments are VM memory, so `strlen(name)`
  and `name[0]` work on them.
- Changed: a comptime function that returns through an overwritten saved frame
  pointer or return address is a compile error instead of running on a forged
  frame. See `docs/COMPTIME_POLICY.md`.
- Fixed: `asprintf` no longer crashes; its format string was passed as a
  variadic argument.
- Changed: comptime libc calls check their pointer arguments against VM
  memory, and `free`, `realloc`, `longjmp` and the wide-integer, decimal and
  overflow operations are confined too; bad pointers are compile errors.
  Strings and structs libc returns from host memory (`strdup`, `strerror`,
  `localtime`, ...) are VM copies, so comptime code can read them. `%n` is
  rejected in comptime `printf`. See `docs/COMPTIME_POLICY.md`.
- Fixed: comptime code can read what granted libc calls return: `getenv`,
  `getpwnam`, `getgrnam`, `localeconv`, `gethostby*`, `getservby*`,
  `getprotoby*`, `getcwd`, `realpath` and the `scandir` list are VM copies, and
  `glob`, `readdir`, `fts_read`, `getaddrinfo`, `wordexp`, `hsearch`,
  `tsearch` and `mmap` results are readable until their release call.
- Changed: comptime libc calls follow the pointers stored in their arguments
  (`strtok_r` save pointer, `iconv` buffers, `mbsrtowcs`/`wcsrtombs` source,
  `insque`/`remque` links, `hsearch` key, `tsearch`/`tfind`/`tdelete`/`twalk`
  roots, `getopt`/`getopt_long` argv and long options, `alphasort` entries,
  `regex_t`) and reject NULL callbacks; a bad pointer is a compile error.
  `hsearch` keys are read-only to comptime code. See
  `docs/COMPTIME_POLICY.md`.
- Fixed: a host fault inside a native call during comptime prints one line and
  exits with status 1 instead of risking a hang on a libc lock. See
  `docs/COMPTIME_POLICY.md`.

## [0.16.0] - 2026-10-17

- Added: `--sandbox` confines the process with the OS sandbox (macOS
  `sandbox_init`, Linux landlock + seccomp): no network, writes only to output
  and temp directories, exec only of cccc and the host C toolchain. See
  `docs/SECURITY.md`.
- Changed: URL `#include` and `#embed` download only with `--allow-url`; cached
  copies still resolve.
- Changed: runtime `dlopen` returns NULL under `--disable-ffi`.
- Changed: `CcccExecutable` and `CcccObject` child cccc processes run with
  `--no-config` and inherit the build's `--comptime-allow`, `--allow-url`,
  `--disable-ffi` and `--ffi-allow`/`--ffi-deny`.
- Changed: comptime loads and stores outside VM memory are compile errors
  instead of host crashes. Compiler builtins work under `--disable-ffi` and
  return names and arrays as VM copies. See `docs/COMPTIME_POLICY.md`.

## [0.15.0] - 2026-10-17

- Added: `CcccObject` build target compiles a cccc source to an object file
  (`cccc --compile=object`) that other targets take with `LinkWith`. See
  `docs/BUILD_MODE.md`.

## [0.14.0] - 2026-10-17

- Added: `-c=object` compiles to an object file with the host compiler and
  does not link. See `docs/NATIVE.md`.
- Changed: repeating `-c` with a different format is an error.

## [0.13.0] - 2026-10-17

- Added: config files. A user file and the nearest project `.cccc.toml` set
  default command-line options in TOML; a project file that grants
  capabilities needs approval first. See `docs/CONFIG.md`.
- Added: `--comptime-allow=<class>[,...]` grants comptime code the `fs`,
  `exec`, `net`, `env`, `dlopen`, `thread`, `signal` and `ipc` capability
  classes, or `all`. See `docs/COMPTIME_POLICY.md`.
- Changed: comptime code can call only a safe subset of libc unless a class is
  granted; calls to anything else are denied.
- Changed: taking the address of `setjmp`, `_setjmp` or `sigsetjmp` is a
  compile error in the VM.
- Fixed: a static or global function pointer initialised with `free`
  (`static void (*p)(void *) = free;`, `{0, realloc, free}`) failed with
  `undefined relocation target: free` in the VM and under `-c=native`.
- Fixed: the address of `signal`, `raise`, `longjmp`, `_longjmp`,
  `siglongjmp`, `dlopen`, `dlsym`, `dlclose` or `dlerror` evaluated to NULL in
  the VM, or failed in a static initialiser; it is now callable through a
  function pointer.

## [0.12.0] - 2026-10-17

- Added: `@range(min, max)` on an integer, enum or bit-field member, with
  `@validate` and `@clamp` generating `T_validate` and `T_clamp` for a struct.
  See `docs/DERIVE.md`.
- Added: `@compare_order(N)` and `@compare_desc` choose the order and direction
  `@compare` uses for a member.
- Added: `@equals`, `@hash`, `@dump`, `@compare`, `@to_json` and `@from_json`
  treat `@owned` members by content.
- Added: `@clone` and `@destroy` work through a pointer to a struct that is
  declared but not yet defined.
- Added: `@bitflags` accepts composite aliases such as `RW = R|W`, and member
  attributes can follow a bit-field width.
- Added: `ConstIntValue(node, &out)` reads an integer constant expression
  argument of a macro or attribute. See `docs/MACROS.md`.
- Added: `@serialize_skip`, `@accessor_skip` and `@constructor_skip` leave a
  member out of `@serialize` / `@deserialize`, the getters and setters, and
  `@generate_constructor`.
- Changed: an `@name` attribute with no registered handler warns by default
  (`-Wunknown-attributes`).
- Fixed: `-c=native` output for array-of-array subscripts, widening casts and
  empty structs.
- Added: `@builder` generates a `T_builder` type with chaining setters and
  `T_build` for a struct, with `@builder_default` and `@builder_required`
  members. See `docs/DERIVE.md`.
- Added: `@clone` and `@destroy` generate `T_clone` and `T_destroy` for a struct,
  deep-copying and freeing the pointer members marked `@owned`. They need
  `#include <stdlib.h>`. See `docs/DERIVE.md`.
- Added: `@compare` generates `int T_compare(const T *a, const T *b)` for a
  struct, ordering by members in declaration order. See `docs/DERIVE.md`.
- Added: `@bitflags` on an enum of power-of-two flags generates `T_set`,
  `T_clear`, `T_toggle`, `T_has` and `T_format`. See `docs/DERIVE.md`.
- Added: `@equals`, `@hash` and `@dump` generate `T_equals`, `T_hash` and
  `T_dump` for a struct, with `@equals_skip` and `@dump_skip` to leave members
  out. `@dump` needs `#include <stdio.h>`. See `docs/DERIVE.md`.
- Added: `@to_json` and `@from_json` generate `T_to_json` and `T_from_json` for
  a struct; they need `#include <cccc/json.h>` as well as `<cccc/derive.h>`.
  See `docs/DERIVE.md`.
- Changed: the built-in attributes (`@serialize`, `@deserialize`,
  `@enum_to_string`, `@enum_from_string`, `@generate_*`) need
  `#include <cccc/derive.h>`; without it they are a compile error that names
  the header.
- Fixed: a comptime-generated function can call a `static` function of the
  program.
- Fixed: `MakeCast` on a `MakeMember` or `MakeSubscript` node crashed the
  compiler.

## [0.11.1] - 2026-10-16

- Fixed: `switch (f(x))` with a function call as the controlling expression
  always took the first matching branch in the VM.
- Fixed: `Serialize`, `Deserialize`, `@serialize` and `@deserialize` need no
  particular alignment of the buffer; `Deserialize` rebuilds the value member
  by member instead of casting the buffer.

## [0.11.0] - 2026-10-16

- Fixed: a guest thread that runs between two `--testing` tests no longer leaves
  its stack in the VM, so the next test no longer runs on freed memory (a
  sporadic crash on macOS). Blocking calls such as `usleep` and `wait` now keep
  the calling thread's thread-local storage across the wait.
- Fixed: a guest signal handler that runs right after a call returns no longer
  replaces that call's result with the signal number.
- Fixed: a `[[cccc::comptime]]` macro call is expanded in `case` labels
  (including ranges), enumerator values, `_Static_assert` conditions and
  file-scope array lengths. See `docs/MACROS.md`.
- Fixed: `@serialize`, `@deserialize`, `@enum_to_string`, `@enum_from_string`,
  `@generate_getters`, `@generate_setters` and `@generate_constructor` accept
  `typedef` declarations as well as tagged ones.
- Fixed: `@serialize` copies bit-fields and the fields of anonymous
  struct/union members.
- Fixed: `@generate_getters`, `@generate_setters` and `@generate_constructor`
  handle array members and anonymous struct/union members.
- Fixed: `@enum_to_string` accepts enums with aliased values; the first name
  wins.
- Fixed: `GenerateSum`, `GenerateMap`, `GenerateReduce` and `GenerateFilter` can
  be called more than once for the same element type.
- Added: `@generate_getters("Prefix")` and `@generate_setters("Prefix")` name
  the functions `Prefix_get_<field>` / `Prefix_set_<field>`, and
  `@generate_accessors` publishes both.
- Added: `StringLiteralValue(node)` reads a string literal macro argument.

## [0.10.8] - 2026-10-16

- Fixed: a thread left running by a passing `--testing` test no longer unbalances
  VLA/`alloca` reclamation in later tests. Reclamation stays off for the rest of
  a run once a thread has been created.
- Fixed: a thread created before the program's first `pthread_self`, mutex or
  TSS call is tracked, so it is reaped at exit.
- Fixed: `--testing` stops the threads a failed or timed-out test left behind,
  and a failed `Assert` in a setup hook, forked `exit_code=` child, worker or
  callback no longer crashes, hangs or re-runs later tests. See
  `docs/TEST_MODE.md`.

## [0.10.7] - 2026-10-15

- Fixed: `--testing` no longer hangs after a test fails an `Assert` or times out.
  A later `exit_code=` test or a test that starts a thread now runs normally.

## [0.10.6] - 2026-10-15

- Fixed: a VLA length expression with a side effect runs once under
  `-c=native`/`-m`, as in the VM. A block-scope typedef of a variably modified
  type evaluates its length where it is declared, in the VM too.
- Fixed: `--testing=native` honours `--test`, `--test-suite`, `--fail-fast`,
  `--test-timeout` and `--list-tests`, and the built binary accepts them
  directly. `--test-format=plain|json` is refused with it. See
  `docs/TEST_MODE.md`.

## [0.10.5] - 2026-10-15

- Fixed: `__builtin_fabs`/`sqrt`/`floor`/`ceil`/`trunc`/`round`/`copysign`/`fmin`/`fmax`/`fma`
  (+ `f`/`l`) with constant arguments fold at compile time, so they are valid in
  static initializers, `constexpr` and `_Static_assert`. See `docs/STDLIB.md`.

## [0.10.4] - 2026-10-15

- Changed: a same-scope typedef redefinition with a different type, or a typedef
  of a name already bound as an enumerator or variable, is an error. A clash
  between two system headers warns. See `docs/TYPES.md`.
- Fixed: `-c=native` and `-m` define a tagless struct or union once under a
  `__cccc_anon<N>` tag, so assigning one anonymous-struct lvalue to another
  builds with the host compiler. See `docs/NATIVE.md`.
- Fixed: `-c=native` defines a `static` whose struct type is declared in the
  function, and a tagless global with no initializer, instead of dropping it.
- Fixed: `tests/host/test_watch_cli.c` builds on Linux.

## [0.10.3] - 2026-10-14

- Added: `--link-arg=ARG` passes `ARG` to the host link line under `-c=native`;
  `AddLdFlag` and `AddFramework` on `CcccExecutable` use it. See
  `docs/NATIVE.md` and `docs/BUILD_MODE.md`.
- Added: the `__sync_*` atomic builtins and the `__sincos*_stret` FFI functions.
- Added: unchecked `format` archetypes (`CFString`, `NSString`, `os_trace`, ...)
  are accepted; an unknown archetype warns.
- Fixed: GNU `extern inline` bodies are inline-only definitions.
- Fixed: `__inline`, `__restrict` and `__thread` spellings, and gnu89 `inline`,
  are accepted before C99/C11.
- Fixed: an SDK `Availability.h` no longer taints `<stdio.h>`; only a file
  identical to cccc's own header is treated as its copy.
- Fixed: `-c=native` declares input functions, types and transitive anchors
  ahead of a replayed implementation-style header, and copies multi-line
  directive comments whole.
- Fixed: `-Wparentheses` parenthesizes operand pairs.
- Fixed: a header that ends in a conditional after its include guard's `#endif`
  (the stb two-include layout) is no longer skipped on a second `#include`.

## [0.10.2] - 2026-10-14

- Added: `__builtin_fabs`, `sqrt`, `floor`, `ceil`, `trunc`, `round`,
  `copysign`, `fmin`, `fmax` and `fma` (and their `f`/`l` forms) without
  `<math.h>`. See `docs/STDLIB.md`.
- Added: `_Float16` as a storage-only type: declarations, layout, pointers and
  prototypes work; using a value is an error. See `docs/COVERAGE.md`.
- Changed: `#include_next` and `__has_include_next` continue into framework
  directories.
- Fixed: attributes that SDK headers use (`availability`, `visibility`, ...)
  no longer run the comptime pass on programs without comptime code.
- Added: framework header lookup. `-F`/`--framework-path` and `--iframework`
  resolve `<Name/X.h>` to `Name.framework/Headers/X.h`, and `--sysroot` adds
  `<sdk>/System/Library/Frameworks`. See `docs/HEADERS.md`.
- Changed: `-F` is `--framework-path`; `--disable-ffi` has no short form.
- Fixed: a byte that is not valid UTF-8 inside a comment is no longer a
  compile error.

## [0.10.1] - 2026-10-14

- Added: `--repl --watch` reloads the files `:load` read when they are saved,
  at the prompt without pressing Enter. See `docs/WATCH.md`.
- Changed: `--watch` reloads only the files that include a changed header
  instead of every file of the program, and watches a header a reload starts
  to include.
- Fixed: a long `--watch` session no longer grows the list of input files by a
  duplicate on every reload.
- Release tarballs include `THIRD_PARTY_NOTICES.md` (chibicc, stb_sprintf,
  dmon, libbacktrace).

## [0.10.0] - 2026-10-14

- Added: `--watch` hot-reloads a running program when a source file is saved
  (changed functions are redefined, globals keep their values), restarts it
  when it exits, and waits for the fix after a compile error. With `--build`,
  or when the file carries `[[cccc::build]]`, a save rebuilds. See
  `docs/WATCH.md`.
- Added: `--watch-path`, `--watch-ignore`, `--watch-debounce`, `--watch-clear`
  and `--watch-restart`.
- Added: `Watch`, `WatchGlob`, `IgnoreWatch` and `BuildWatching` in
  `building.h`.
- File watching uses the vendored dmon library (`src/dmon.h`); macOS builds link
  CoreServices.

## [0.9.2] - 2026-10-14

- Fixed: a debugger condition, return-value expression or REPL `:type`
  expression with tokens after the expression (`x == 1 garbage`) is an error
  instead of being read as the part before them.
- Fixed: `arr[i]++`, `arr[i] += k` and the same on a multi-dimensional or
  struct-member local array no longer tag the array under `-3`.
- The `test` build target also runs the host tests (`tests/host/test_*.c`).

## [0.9.1] - 2026-10-14

- Fixed: a debugger condition that names a `__block` local, a variable-length
  array or a struct or union parameter reads its value (a `__block` condition
  never fired).
- Fixed: a debugger condition with a compile error (a non-scalar result, or a
  block that captures an array or `__block` local) prints the error and counts
  as false instead of ending the process.
- Fixed: a debugger condition reads paused-frame locals after a string literal
  and inside statement expressions.
- Fixed: a block literal in a debugger condition captures paused-frame locals
  by value.
- Fixed: `++`, `--` and compound assignment on a local no longer record its
  address under `--dangling-pointers`, which removes a hashmap write per
  update and a stale tag a later frame could hit.
- Fixed: re-taking an address under `-3` no longer leaks its provenance entry.
- Fixed: a block-scope `_Thread_local` without `static` or `extern` is an error,
  as in gcc and clang.
- Fixed: a block-scope `static _Thread_local` variable is private to each
  thread instead of shared.

## [0.9.0] - 2026-10-14

- Fixed: the debugger's `reload` and `fix` print their compile errors (they
  were silent under `-g`).
- Fixed: a `reload` of a file with `[[cccc::comptime]]` functions leaves the
  session's comptime functions in use. It refuses a changed or new comptime
  function or variable, a file-scope comptime call, and a new or changed
  function that calls a comptime function; `fix` refuses such a call with a
  clear message.
- Changed: a debugger condition or REPL expression that only reads program
  state gives back its string literals, block literals and labels too, and
  data freed below newer data is reused by later conditions.
- Fixed: `--dangling-pointers` no longer reports a variable-length array's
  pointer slot as dangling when an earlier call left a stale tag at that
  address.
- Fixed: `[[cleanup]]` written before the type in a `for` initializer
  (`for (__attribute__((cleanup(f))) int v = 0; ...)`) now runs its handler
  when the loop ends.
- Fixed: a `for` initializer accepts any declaration: C23 `auto`, `constexpr`,
  `_Alignas`, `static`, `extern` and `typedef`. Before C23, the last three
  warn under `-Wpedantic`; `_Thread_local` without `static`/`extern` is an
  error. A `const` or `constexpr` initializer is no longer rejected as an
  assignment.
- Added: debugger `return` and `restart` run the `[[cleanup]]` handlers the
  popped frames still owe; `return -n` and `restart -n` skip them.
  `cc_debug_return` and `cc_debug_restart` take a `run_cleanups` argument.
- Fixed: the address a `[[cleanup]]` handler receives is no longer tagged for
  dangling-pointer detection (`-3`), which could report a stale frame epoch.
- Added: the debugger's `reload <file>` and the REPL's `:reload <file>` re-read
  an edited source file and redefine the functions whose bodies changed;
  globals and statics keep their values. Embedders use `cc_debug_reload` and
  `cc_repl_load_file`.
- Fixed: a conditional breakpoint (and `print`, `return <expr>`) no longer
  trips dangling-pointer detection (`-3`) when a returned frame left a
  `&local` tag on the slot being read.
- Added: the REPL redefines functions (hot reload). Direct calls, function
  pointers and host callbacks reach the new body; block-scope statics keep
  their storage. Embedders use `cc_repl_init`, `cc_redefine_function` and
  `cc_repl_eval`.
- Added: debugger frame control. `bt`, `frame`, `up` and `down` select a call
  frame (`print` reads its locals); `return [expr]` pops it as if it returned
  `expr`; `restart` re-enters it from the start with its original arguments
  (explicit `-g`). Embedders use `cc_debug_return` and `cc_debug_restart`.
- Added: debugger `fix <function>` replaces a function while paused (edit and
  continue with `restart`). Embedders use `cc_debug_fix`.
- Fixed: long REPL and debugger sessions no longer grow the VM's text and data
  segments: expression and `return <expr>` wrappers are given back after use,
  and conditional breakpoints with the same condition in one function share
  one compiled wrapper that is released when its breakpoints are deleted.
  Code freed below newer code is reused by later conditions.
- Fixed: the debugger's symbol table grows on demand; `print` and watchpoints
  find globals and locals past the first 4096 symbols.
- Added: `fix <function>` opens `$VISUAL`/`$EDITOR` on the function's current
  source when a terminal is attached, and offers to re-edit on a compile error.
  Macros of the last file expand in `fix` source.
- Fixed: `break file:line` finds code compiled at the REPL or by `fix`;
  breakpoints follow a redefined function.
- Fixed: a conditional breakpoint evaluating to a negative number counted as
  an evaluation error; a parse error in a breakpoint condition no longer
  unwinds into the program's error handler; a REPL expression unit no longer
  renumbers the stack offsets of the function defined before it.
- Fixed: a REPL function defined after an earlier prototype line is compiled;
  every REPL definition after the first is no longer parsed as a nested
  function; a `static inline` function defined at the REPL is compiled.

## [0.8.5] - 2026-10-12

- Added: `--asm-passthru` accepts bit-field output operands (`=r`, `+r`); a
  bit-field with a memory constraint is a compile error.
- Changed: tests run through `build.c` targets. `test` runs the `[[cccc::test]]`
  suites in VM and `-c=native` mode; `test_warnings`, `test_serialize`,
  `test_build_mode`, `test_safety`, `test_parallel`, `test_macros` and
  `test_misc` (all: `test_extra`) run the single-file tests. The Python
  runner (`tools/run_tests.py`, `tools/tests.py`, `tools/testing/`) is gone.

## [0.8.4] - 2026-10-11

- Added: GNU extended `asm` parses with operands, clobbers and `goto` labels
  and is emitted verbatim under `-c=native`/`-m`. The VM leaves outputs
  untouched; `--asm-passthru` passes the operands to one batched host thunk
  build.
- Fixed: rvalue expressions (arithmetic, shifts, `?:`, comma, casts, calls,
  assignment and `++`/`--` results, statement expressions) drop
  `const`/`volatile`/`restrict`/`_Atomic`. Assigning to or taking the address
  of a comma, call or cast result is a compile error.
- Fixed: `-c=native` assigns through a compound literal or one of its members
  (`(int){3} = 4`, `(struct P){1,2}.x = 5`).
- Fixed: `-c=native` emits no `-Wunused-value` noise for a discarded
  `_Atomic` `++`/`--`/`op=` or a discarded comma operand.
- Fixed: postfix `++`/`--` on an `_Atomic` operand yields the CAS loop's
  old value, and `int a = ++ai;` on an `_Atomic int` builds under Apple clang.
- Fixed: an initialised flexible-array-member global keeps its declared
  struct type in expressions (`sizeof`, `typeof`, `&g + 1`, struct copy); a
  non-empty flexible initializer on an automatic object is a compile error.
- Fixed: a `static _Thread_local` global is declared once under gcc.
- Fixed: a diagnostic caret mirrors tabs on tab-indented source lines.
- Changed: libbacktrace is a git submodule (`vendor/libbacktrace`); an
  uninitialised submodule builds without it.

## [0.8.3] - 2026-10-10

- Fixed: casting an unsigned (or `_Bool`/pointer) scalar to a `_BitInt` wider
  than 64 bits zero-extends in the VM; it used to sign-extend, so
  `(_BitInt(256))0xffffffffffffffffull` came out as -1.
- Fixed: unary `+`, `~`, `<<` and `>>` promote a `char`/`short`/`_Bool`/enum
  operand to `int`, so `sizeof(~c)` is 4 as in gcc and clang.
- Added: `-c=native`/`-m` lower anonymous struct/union members, flexible array
  members and `&(struct S){...}.member` in a struct or union with a
  `_BitInt(N>128)` bit-field, and a global initializer keeps the pointers
  inside such a struct. A pointer in a union or at a `packed` offset is still
  refused.

## [0.8.2] - 2026-10-10

- Added: `-c=native`/`-m` lower a struct or union with a bit-field whose
  declared type is a `_BitInt` wider than 128 bits, by emitting it as opaque
  bytes in CCCC's own layout. Anonymous and flexible array members in such a
  struct, and pointers in its global initializer, are still refused.
- Fixed: `_Alignof(expr)` and `__alignof__(expr)` report a typedef's
  `aligned(N)` when the expression's type is that typedef (`*p`, `p[1]`,
  `-g`, `g + g`), and the plain type's alignment when the result is another
  type (`g + 1`). Under `--compiler-family=clang` a cast keeps the typedef's
  alignment too.
- Added: `-mavx`, `-mavx2` and `-mavx512f` on x86_64. They define `__AVX__`,
  `__AVX2__` and `__AVX512F__`, raise gcc's cap on C11 `_Alignof(type)` of a
  wide vector to 32 or 64, and are forwarded to `-c=native`'s compiler.
- Fixed: `_Alignof(type)` and `__alignof__(type)` of a typedef with
  `aligned(N)` report `N` instead of the underlying type's alignment.

- Fixed: on Linux x86_64 under `--compiler-family=gcc`, C11 `_Alignof(type)`
  and `_Alignas(type)` of a 32- or 64-byte vector (or a struct, union or array
  holding one) report gcc's 16 instead of the vector's size. `__alignof__`,
  `_Alignof expr` and `-c=native` constants are unchanged.
- Added: `__alignof__` and `__alignof` are keywords available before C11.

## [0.8.1] - 2026-10-06

- Added: under `-2` and `-3`, a subscript directly over a fixed-size local or
  global array (`buf[k]`, `m[i][j]`, `s.arr[k]`) is bounds-checked at the
  access. `a[size]` and negative indices are reported; `&a[size]` and
  `a + size` stay legal. A struct's trailing array is treated as flexible.
- Fixed: `-x cl -m`/`-c=native` run outside the repo (no `-I`) no longer drops
  the OpenCL typedefs (`float4`, `uint`, ...) from the output.
- Fixed: `-c=native` no longer fails the layout assertion for a struct holding a
  32- or 64-byte vector under x86_64 gcc.
- Fixed: `p++`, `p--` and `p[-1]` on a pointer into stack or global memory no
  longer report "Negative array index" under `-2` and `-3`.
- Fixed: `--dangling-pointers` no longer reports a live frame's own array
  access (`buf[i]`, `m[i][j]`, `s.arr[i]`, including `+=` and `++`) as
  dangling when a returned frame's local once occupied that address.
- Fixed: locals and parameters with alignment above 8 (`_Alignas(N)`,
  `__int128`, wide `_BitInt`, wide vectors) have correctly aligned addresses
  in the VM, and `--dangling-pointers` tracks the aligned address.
- Fixed: `vector_size` types are aligned as the host ABI aligns them (capped
  at 16 on aarch64 and macOS), so locals, struct layout and `-c=native`
  agree.

## [0.8.0] - 2026-10-05

- Added: GNU `__auto_type` declares a variable typed from its initializer.
- Added: `-Wauto-declarator`, part of `-Wall`, flags an `auto` or `__auto_type`
  declaration that gcc rejects (a pointer declarator such as `auto *p = &x;`,
  or several declarators) under `--compiler-family=gcc`, the default. cccc
  accepts the declarations.
- Fixed: a declarator attribute after a C23 `auto` name
  (`auto t __attribute__((unused)) = a;`) is accepted.
- Fixed: a `cleanup` attribute on a variable-length array runs at scope exit
  and receives a pointer to the array, in the VM and under `-c=native`. A
  pointer-to-VLA local with both a `cleanup` and an initializer compiles under
  `-c=native` instead of failing with "redefinition".
- Fixed: the `cleanup` function of a `__block` variable receives the
  variable's own address in the VM.
- Fixed: a VLA declared in a `for` initializer (`for (int n = 3, v[n], i = 0;
  ...)`) compiles under `-c=native`, `-m` and `-c=generated` instead of
  failing with "cannot be serialized to C".
- Fixed: `-Wattributes` warns that `cleanup` does not apply to types in a cast,
  `sizeof` or `__typeof__` type-name, as gcc does.
- Fixed: `__alignof__(v)` and `_Alignof(v)` on a variable or struct member
  report its declared `aligned(N)` / `_Alignas(N)` alignment, not just its
  type's.
- Fixed: `-Wtautological-compare` no longer reports a self-comparison for
  operands that fold to a constant, such as `sizeof(struct P) == 8`.

- Fixed: subscripting a vector rvalue (`(a + b)[0]`, `f()[3]`) is accepted
  instead of failing with "not an lvalue". Assigning to such a lane is still
  an error.

- Fixed: `vector_size` after a pointer, array or function declarator
  (`int *q VS;`, `int b[2] VS;`, `int f(void) VS;`) vectorizes the innermost
  scalar, as in gcc. It was rejected as not a scalar type.

- Fixed: `vector_size` written before the type or after the type specifier
  (`[[gnu::vector_size(16)]] int v;`, `int __attribute__((vector_size(16))) v;`)
  now makes a vector, as in gcc. It was a parse error in declarations, and
  silently ignored in cast, compound-literal and `sizeof` type-names.

- Fixed: compile time no longer grows quadratically with the number of
  globals. A 54,000-line file with 6,000 functions compiles in 0.5 s instead
  of 5.5 s.
- Fixed: computing token columns no longer costs about 0.2 s on every compile
  that uses comptime.
- Fixed: GNU attributes that `__has_attribute` reports as recognized, such as
  `cold`, `hot`, `noinline` and `always_inline`, are accepted silently instead
  of warning "unknown attribute" under `-Wattributes`.
- Fixed: an unknown attribute after a function declarator warns once instead
  of three times.
- Fixed: an attribute after a parenthesised declarator, as in
  `int (*fp)(void) __attribute__((aligned(16)))`, is accepted instead of
  failing with "expected ','". Function attributes such as `format` and
  `nonnull` on a function pointer apply to calls through it.
- Fixed: `[[__gnu__::name]]` is accepted as `[[gnu::name]]`, reserved
  `__name__` spellings work inside `[[...]]`, and `__has_c_attribute(gnu::x)`
  reports recognized GNU attributes.
- Fixed: `-c=native` runs `cleanup` attributes instead of dropping them.
- Fixed: a `break`, `continue`, `return` or `goto` that leaves a scope before a
  cleanup variable's declaration no longer runs that variable's cleanup.
- Fixed: cleanup variables declared in a `for` header or inside a statement
  expression `({ ... })` are cleaned up.
- Fixed: a `cleanup` attribute applies only to the automatic variable that
  names it. A declaration typed from that variable (`__typeof__(v) t`) no
  longer inherits it.
- Fixed: a `cleanup` attribute at the start of a declaration
  (`__attribute__((cleanup(f))) int a, b;`, `[[gnu::cleanup(f)]] int a;`,
  `int __attribute__((cleanup(f))) *p;`) applies to every declarator instead
  of being dropped, and `int a, __attribute__((cleanup(f))) *p;` applies it to
  `p`.
- Changed: as in GCC, `cleanup` is ignored on a typedef, struct member,
  parameter, function, global or `static` local, with a `-Wattributes`
  warning. Static locals and variables of such a typedef no longer run it. A
  C23 `[[gnu::cleanup(f)]]` after the type specifier is ignored.
- Added: `--vm-profile` reports comptime execution in its own section, and
  works with `-c=native`, `-c=generated` and `-m`. With `--json`, the comptime
  profile is a nested `"comptime"` object.
- Fixed: `--vm-profile` no longer drops `main`'s counts when the program
  registers an `atexit` handler. The report no longer has a `cycles` line or
  JSON key; it counted only the last VM entry, so use `total_opcodes`.

## [0.7.3] - 2026-10-02

- Fixed: a `#pragma omp` inside a function body in an emit block no longer
  fails to compile. It now builds an OpenMP region, as it would in ordinary
  source, and is still kept in the emitted output.
- Fixed: `-Wunused` no longer reports a function label as unused when its only
  `goto` is spliced in from a `Quote()`/`QuoteLazy()` template.

## [0.7.2] - 2026-10-01

- Fixed: `-c=generated` no longer copies `#pragma omp` lines, `#include <omp.h>`
  or its guard into the output. A region in macro-generated code runs on the
  thread pool, and the runtime is emitted only when generated code needs it.
  `-m` and `-c=native` no longer replay `#pragma omp` at file scope.
- Added: `_Pragma("omp ...")` in a `Quote()` template builds an OpenMP region.
- Fixed: `-Wlogical-op` and `-Wtautological-compare` no longer fire inside
  `#if`/`#elif` expressions, such as those in the bundled `<stddef.h>`.

## [0.7.1] - 2026-10-01

- Fixed: a call to a single-return `static inline` function evaluated its
  arguments more than once, could report a spurious "not an lvalue", and could
  clobber the caller's locals. Such calls are now ordinary calls.

## [0.7.0] - 2026-10-01

- Added: OpenCL C 1.2 kernels. A `.cl` file, or `-x cl`, is read as OpenCL C:
  `__kernel`/`__global`/`__local`/`__constant`/`__private`, the `get_*_id` and
  size functions, `barrier`, `mem_fence`, the 1.2 atomics (including
  `atomic_xchg` on `float`), vector types of 16, 32 and 64 bytes with
  swizzles and vector literals, and `-cl-std=CL1.2`. See `man/OPENCL.md`.
- Added: `<cccc/kernel.h>` and `<cccc/opencl.h>` are embedded in the compiler,
  so they resolve from any directory without `-I`.
- Fixed: `auto`, `typeof_unqual`, `__atomic_fetch_*` and `_Atomic` compound
  assignment on a `[[cccc::global]]`, `[[cccc::local]]` or
  `[[cccc::constant]]` object gave the compiler's temporary that address space,
  and kernel code rejected it as "a global-memory object on the stack".
- Limitation: no vectors under 16 bytes (`float2`, `int2`, ...), no 128-byte
  vectors, no OpenCL built-in function library, no `half`.

## [0.6.0] - 2026-10-01

- Added: `-c=native` and `-m` run `cccc_launch`, the work-item builtins,
  barriers and `[[cccc::local]]` memory on CPU threads. Kernels without a
  barrier run their work-groups in parallel on the thread pool; kernels with a
  barrier run a thread per work-item. See `man/KERNELS.md`.
- Fixed: `-m` emitted a call to an undefined `__cccc_launch` for a kernel
  launch.
- Limitation: `--test-run` and `-c=generated` do not support `cccc_launch`; a
  native barrier kernel starts a thread per work-item for every group.

## [0.5.0] - 2026-10-01

- Added: `-fopenmp` parses `#pragma omp` (`parallel`, `for`, `parallel for`,
  `critical`, `atomic`, `barrier`, `single`, `master`, with `private`,
  `firstprivate`, `shared` and `reduction`) and the VM runs each region on one
  thread. `<omp.h>` provides the runtime functions. See `man/OPENMP.md`.
- Added: `lastprivate` on `for` and `parallel for`, and `copyprivate` on
  `single`.
- Added: `-c=native` and `-m` run OpenMP regions on real threads from a thread
  pool emitted into the output; `num_threads`, `if`, `critical`, `atomic`,
  `barrier`, `single`, `reduction` and the `omp_*` runtime work as in OpenMP.
- Fixed: the compare-and-swap loop behind `__atomic_fetch_<op>` started with a
  plain read that raced with other threads' updates.
- Limitation: native OpenMP has no `ordered`, `dynamic`/`guided` schedules,
  pointer loop variables, `atomic capture` blocks or Windows support;
  `copyin`, `linear` and `threadprivate` are not supported.

## [0.4.1] - 2026-10-01

- Fixed: the macOS release job failed on flaky tests. The SIGCHLD siginfo and
  aio submission tests in `test_suite_posix.c` are skipped on macOS.

## [0.4.0] - 2026-10-01

- Added: `<cccc/kernel.h>` runs `[[cccc::kernel]]` functions over a grid of
  work-items in the VM. `cccc_launch(kernel, CCCC_RANGE(...), CCCC_RANGE(...),
  args...)` takes a kernel function or function pointer, and checks the
  arguments like a call. See `man/KERNELS.md`.
- Added: work-item builtins (`cccc_global_id`, `cccc_local_id`,
  `cccc_group_id`, the size queries, `cccc_work_dim`) and `cccc_barrier`.
- Added: `[[cccc::local]]` objects in a kernel body and `CCCC_LOCAL(bytes)`
  parameters live in per-work-group memory, under the VM's bounds checks.
- Added: `--kernel-max-group-size=N` (default 256).
- Fixed: a thread that faulted was not reported by the thread runner.
- Limitation: `-c=native` rejects the launch and builtins; kernel arguments
  must be integers, pointers or floats (up to 8 of each kind).

## [0.3.2] - 2026-10-01

- Fixed: `--sysroot` and `--use-system-headers` failed with "expected ','" on
  glibc 2.43 and newer.
- Fixed: `BuildRoot()` returned a dangling pointer, so `DirExists` and
  `FileExists` on it failed intermittently.

## [0.3.1] - 2026-09-30

- Fixed: `defined(__has_c_attribute)`, `#ifdef __has_builtin` and the same
  test for every other `__has_*` operator were false. The operators are now
  visible to `defined`, `#ifdef` and `#ifndef`, and evaluate outside `#if`
  as well (`int n = __has_builtin(__builtin_expect);`).
- Fixed: `#include_next` failed with "cannot open file" after the including
  header had itself included another header. `#include_next` and
  `__has_include_next` now search from the directory after the one the
  current file was found in; `__has_include_next` no longer always returns
  `0`.
- Docs: the `[[cccc::kernel]]` guard in `man/ATTRIBUTES.md` uses a nested
  `#if defined(__has_c_attribute)`, which is valid in C++ and Metal too.

## [0.3.0] - 2026-09-30

- Checked arrays: `int a _Checked[10]` / `char s _Nt_checked[11]` make the
  declared extent part of the array's checked type, so indexing is
  bounds-checked against it and decay to an unchecked pointer carries the
  bounds along. Multidimensional and variable-length checked arrays are
  compile errors. See `man/SAFETY.md`'s "Checked Arrays" section.
- Bounds-safe interfaces: a call passing a checked pointer to a parameter
  with declared bounds is verified at the call site (`CHKAB`) that the
  argument's own bounds imply the parameter's. An annotated parameter needs
  no extra attribute and places no restriction on an unchecked caller.
- Fixed: the VM loaded a clobbered register when an operand of
  `atomic_store*`, `atomic_exchange`, `atomic_compare_exchange_*` or
  `ckd_add/sub/mul` contained a call (a store stored the byte offset; the
  exchange and compare-exchange forms crashed).
- Fixed: an assignment stored a wrong value when its lvalue's address
  expression contained a block call, a wide `_BitInt` operation or a
  statement-expression.
- Fixed: `-c=native` emitted an invalid comparison between an `_Atomic`
  scalar load and a constant (`(_Atomic unsigned)7`).

- Checked-pointer bounds casts: `[[cccc::assume]]`/`[[cccc::dynamic]]`, the
  entry point for converting an unchecked pointer into a checked one.
  Attach in a cast's type-name alongside the claimed checked kind/bounds
  form (cast-only — a compile error on a declarator). `assume` takes the
  claim on trust with no runtime check; `dynamic` verifies it against the
  source's own declared-checked bounds via the existing `CHKAB` opcode,
  with a compile error when the source has no verifiable bounds. Both
  desugar to a compiler-generated declared-checked local, so every existing
  checked-pointer pass (`CHKR`, propagation, `CHKAB`) sees an ordinary
  checked variable with no new resolution machinery. The sanctioned
  unchecked→checked conversion inside a checked region, exempt from its
  cast ban. Also new: `dynamic_check(cond)` /
  `__builtin_cccc_dynamic_check(cond)` (with `_Dynamic_check(cond)` as a
  Checked-C-compat alias, recognized only when no symbol of that name is in
  scope) — a programmer bounds assertion that traps via the new `CHKDC`
  opcode when `cond` is false, under `--checked-pointers`; a no-op
  otherwise. See `man/SAFETY.md`'s "Checked Pointers" § "Bounds casts" and
  § "`dynamic_check`".
- Checked regions: `[[cccc::checked]]`/`[[cccc::unchecked]]` on a function
  definition or compound statement, `#pragma cccc checked/unchecked
  begin/end`, and the Checked C keyword spellings `_Checked { ... }` /
  `_Unchecked { ... }` (recognized positionally, not as reserved keywords, so
  an existing identifier of either spelling is unaffected), require every
  pointer declared within their extent to be a checked kind
  (`single`/`array`/`ntarray`) and forbid casting to or between unchecked
  pointer types there — the incremental-migration half of the
  checked-pointer layer. Always-on compile-time diagnostics, independent of
  `--checked-pointers`; see `man/SAFETY.md`'s "Checked Regions" section.

## [0.2.0] - 2026-09-11

- Inline build recipes and tests alongside `main()`: a single `.c` file can
  now carry `main()`, `[[cccc::test]]` functions, and a
  `[[cccc::build]]`/`[[cccc::build_target]]` recipe together, each invoked
  by its own flag (`cccc`, `cccc --testing`, `cccc --build`). `--build` no
  longer rejects a script for defining `main()`; a file with
  `[[cccc::build_target]]` factories and no entry now runs all of them
  automatically under `--build`.
- New `--no-emit-tests` flag: drops `[[cccc::test]]` bodies from
  `-c=native`/`-c=generated` output entirely, instead of emitting them
  inert.
- `RunCustom` build-script shell: builtins now honour redirects and pipes,
  the last same-direction redirect wins, pipe file descriptors are
  `CLOEXEC`, multi-redirect and `$(...)` command substitution work, and a
  pipeline no longer leaks write-end file descriptors or deadlocks.
- `#if`/`#ifdef` `defined()`/`__has_*` operators are now recognized when
  revealed by macro expansion, not only in the raw source text; an
  unrecognized `__has_*` operator now gets its own diagnostic.
- `--sysroot` now resolves the correct multiarch include directory, and
  `asm-label`/attribute ordering under `--sysroot` is fixed.
- `sys/statvfs.h` gets a real-header hand-off (closing out the
  self-hosting type-shadowing audit).
- A URL `#include` now mirrors nested project-header includes it reaches,
  and its default cache directory is resolved before `--url-cache-clear`
  checks for one.

## [0.1.0] - 2026-09-06

- Initial release.
