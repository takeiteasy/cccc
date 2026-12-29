# Features

CCCC is a C23 toolchain that runs programs on a built-in bytecode VM or lowers them to portable C, and acts as a drop-in frontend for `cc`/`clang`/`gcc`.

## Language

| Feature | Details |
|---|---|
| **Compile-time macros** | `[[cccc::comptime]]` functions run during compilation: rewrite call sites, generate functions, globals and types ([macros.md](macros.md)) |
| **Syntax macros and readers** | Comptime functions that rewrite tokens, or turn backtick text into C, before the parse ([macros-syntax.md](macros-syntax.md), [macros-readers.md](macros-readers.md)) |
| **Custom operators** | `<cccc/operators.h>`: `+`, `==`, `[]` and the rest on structs ([operators.md](operators.md)), new spellings such as `**.`, and `<=>` ([macros-operators.md](macros-operators.md)) |
| **Pragma handlers** | Comptime functions that handle your own `#pragma` lines and `begin`/`end` blocks ([macros-pragmas.md](macros-pragmas.md)) |
| **Attributes** | GNU `__attribute__`, C23 `[[...]]` and the `@name` shorthand ([attributes.md](attributes.md)) |
| **Methods** | `<cccc/methods.h>`: functions in a struct's body, `v.len()` and `Vec2.make(1, 2)` ([methods.md](methods.md)) |
| **Arguments** | `<cccc/arguments.h>`: `f(1, .c = 3)` and `int b @default(41)` ([arguments.md](arguments.md)) |
| **Constructors** | `<cccc/constructors.h>`: `Vec2(3, .y = 4)`, `int y = 0;` in a struct and `@ctor` ([constructors.md](constructors.md)) |
| **`new` and `delete`** | `<cccc/new.h>`: `new Vec2(3, 4)` on the heap, and `delete v`, which calls `destroy` ([new.md](new.md)) |
| **Generated functions** | `<cccc/derive.h>`: `@equals`, `@hash`, `@compare`, `@dump`, `@clone` and `@destroy` write `==`, a hash, `<`, printing, copying and freeing from a struct's members, `@json` and `@text` write a struct out and read it back, `@accessors` and `@validate` guard its members, and `@to_string` and `@bitflags` name enum constants ([derive.md](derive.md)) |
| **Checked pointers** | `@single`, `@array`, `@ntarray` and `@count(n)` bound pointers and arrays, checked at run time in the VM and in native builds ([checked-pointers.md](checked-pointers.md)) |
| **Borrow checker** | Finds use after free, double free and leaks when compiling, and `@borrowed` code refuses what cannot be proven ([borrow.md](borrow.md)) |
| **safe-c marks** | `<cccc/safec.h>` checks code marked for safe-c: `__counted_by(n)`, `_Owned`, `_Nullable` and more ([safec.md](safec.md)) |
| **C23 and extensions** | C89 through C23, GNU and MS extensions ([coverage.md](coverage.md)) |
| **Decimal floating point** | `_Decimal32/64/128` parse, type-check and lower to a native build/`--emit=expanded` output; the VM does not run them |

## Tooling

| Feature | Details |
|---|---|
| **Testing** | `[[cccc::test]]` and `Assert*` in the same file as `main()`, TAP output ([testing.md](testing.md)) |
| **Build system** | `cccc build` scripts written in C, with targets, profiles, cross-compilation and caching ([build.md](build.md)) |
| **Debugger** | GDB-like breakpoints, watchpoints, edit-and-continue, debug-on-crash ([debugger.md](debugger.md)) |
| **REPL** | Declarations persist across the session; expressions print a typed result ([repl.md](repl.md)) |
| **Watch** | `--watch` reloads a program or rebuilds on save ([watch.md](watch.md)) |
| **Config files** | `.cccc.toml` with a trust prompt ([config.md](config.md)) |
| **Warnings** | gcc/clang-style `-W` categories and `-Werror` ([warnings.md](warnings.md)) |
| **URL includes** | `#include <https://...>` and `#embed <https://...>`, opt-in ([headers-native.md](headers-native.md)) |
| **JSON reflection** | `--emit=decls` dumps declarations for FFI wrapper generators |

## Runtime

| Feature | Details |
|---|---|
| **VM heap** | `malloc`/`free` on a VM-managed heap with double-free detection and `alloca`/VLA reclamation ([vm-heap.md](vm-heap.md)) |
| **VM safety** | `-0`..`-3` and `--safety=` turn on bounds, use-after-free, dangling-pointer, uninitialised-read, overflow, canary, leak, type and control-flow checks; `--test-run` smoke-tests a program before a native build ([safety.md](safety.md)) |
| **Thread checks** | Double-lock, lock-order, data-race and mixed atomic access diagnostics with `-fthread-safety` ([threading.md](threading.md#race-and-deadlock-checks)) |
| **Sandboxing** | `--sandbox` and comptime policy for untrusted code ([security.md](security.md), [comptime-policy.md](comptime-policy.md)) |

## Output

| Feature | Details |
|---|---|
| **Lowering to C** | a native build lowers the program to portable C and builds it with a host compiler; `--emit=expanded` and `--emit=lowered` write the C out ([native.md](native.md)) |
| **Source maps** | JSON export for IDE integrations ([debugger-source-map.md](debugger-source-map.md)) |
