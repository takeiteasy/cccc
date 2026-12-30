# cccc

> [!WARNING]
> **WARNING!** Work in progress. It relatively stable and able to fully compile itself but expect api/syntax/features changes.

> [!NOTE]
> This project was made largely or entirely with AI.

`CCCC` (**C**omprehensive **C** **C**ompiler **C**ompanion) is a C23 toolchain that works as a drop-in frontend for your native compiler (`cc` / `clang` / `gcc`). It runs C directly on a built-in bytecode VM, or lowers it to portable C for the native compiler to build. It works alongside those compilers and is not designed to replace them.

CCCC adds compile-time macro expansion and AST building to C: functions marked `[[cccc::comptime]]` run inside the VM during compilation, and the result can be lowered to C and forwarded to your native compiler. A test framework and a build system are built in, so a project needs no external test runner or build tool.

Targets **macOS** (aarch64) and **Linux** (aarch64/x86_64). Release builds: [github.com/takeiteasy/cccc/releases](https://github.com/takeiteasy/cccc/releases). Issues: [github.com/takeiteasy/cccc/issues](https://github.com/takeiteasy/cccc/issues). Generated API docs for the public headers: [takeiteasy.github.io/cccc](https://takeiteasy.github.io/cccc/).

- **Use it like `cc`**: `cccc file.c` builds a native program with your own compiler, and `cccc run file.c` runs it at once on the VM.
- **Compile-time code in C**: functions that run during compilation, inspect your types and generate code. No second language to learn.
- **Newer language features, as libraries**: methods, operators on structs, constructors, default and named arguments, `new` and `delete`. Include the ones you want; the rest of your file stays C.
- **Generated functions**: `==`, hashing, sorting, printing, copying, JSON and more, each from a mark on a struct.
- **Memory safety when you ask for it**: a borrow checker at compile time, bounds-checked pointers in native builds, and a VM that reports overflows, leaks and use after free.
- **Little or no overhead**: inline methods, operators, arguments and constructors compile to the same machine code as the C you would write by hand, and the borrow checker adds none. [What each library costs](docs/library-cost.md).
- **No lock-in**: the output is portable C that `clang` or `gcc` builds, and you can keep it.
- **Tools included**: tests, a build system, a debugger, a REPL and reload on save, in one binary.

## Examples

### Compile-time macros, tests and build recipes

A `[[cccc::comptime]]` function is ordinary C that CCCC runs *during* compilation. It can fold constants, build AST fragments with `Quote(...)` templates (`$1` splices an argument in), emit whole declarations into the program. Tests and build recipes live in the same file.

```c
#include <cccc/building.h>
#include <cccc/testing.h>
#include <cccc/reflection.h>
#include <stdio.h>

typedef struct { int x, y; } Vec2;

// A call-site macro: the call is replaced by the returned template.
[[cccc::comptime]] Node *square(Node *x) {
    return Quote("($1) * ($1)", x);
}

// A comptime function in a global initializer folds to a constant.
[[cccc::comptime]] Node *pow2(Node *k) {
    return Quote("1 << ($1)", k);
}

// A file-scope macro that emits a function over the struct.
[[cccc::comptime]] Node *emit_vec2_dot(void) {
    return Quote("{ int vec2_dot(Vec2 a, Vec2 b) {"
                 "      return a.x * b.x + a.y * b.y; } }");
}
emit_vec2_dot();

int TABLE_SIZE = pow2(8);                  // 256, computed at compile time

int main(void) {
    Vec2 a = { 3, 4 };
    Vec2 b = { square(2), 5 };                  // square(2) -> (2) * (2)
    printf("%d %d\n", TABLE_SIZE, vec2_dot(a, b));   // 256 32
    return 0;
}

// Discovered and run by `cccc --testing readme_comptime.c`.
[[cccc::test]] void dot_product(void) {
    Vec2 a = { 3, 4 }, b = { square(2), 5 };
    AssertEq(vec2_dot(a, b), 32);
}

// Run by `cccc build readme_comptime.c`.
@build("default") BuildTarget *demo(Builder *ctx) {
    BuildTarget *t = CcccExecutable(ctx, "demo");
    AddSource(t, "readme_comptime.c");
    return t;
}
```

`cccc run readme_comptime.c` runs `main()` on the VM, `cccc -o demo readme_comptime.c` builds a native binary, `cccc --testing readme_comptime.c` runs the `[[cccc::test]]`, and `cccc build readme_comptime.c` runs the `@build` recipe. See [docs/macros.md](docs/macros.md), [docs/testing.md](docs/testing.md) and [docs/build.md](docs/build.md).

More programs are in [`examples/`](examples). The bundled libraries in [`include/cccc/`](include/cccc) are worked examples of comptime code too.

## Features

### Language

| Feature | Details |
|---|---|
| **Compile-time macros** | `[[cccc::comptime]]` functions run during compilation: rewrite call sites, generate functions, globals and types ([macros.md](docs/macros.md)) |
| **Syntax macros and readers** | Comptime functions that rewrite tokens, or turn backtick text into C, before the parse ([macros-syntax.md](docs/macros-syntax.md), [macros-readers.md](docs/macros-readers.md)) |
| **Custom operators** | `<cccc/operators.h>`: `+`, `==`, `[]` and the rest on structs ([operators.md](docs/operators.md)), new spellings such as `**.`, and `<=>` ([macros-operators.md](docs/macros-operators.md)) |
| **Pragma handlers** | Comptime functions that handle your own `#pragma` lines and `begin`/`end` blocks ([macros-pragmas.md](docs/macros-pragmas.md)) |
| **Attributes** | GNU `__attribute__`, C23 `[[...]]` and the `@name` shorthand ([attributes.md](docs/attributes.md)) |
| **Methods** | `<cccc/methods.h>`: functions in a struct's body, `v.len()` and `Vec2.make(1, 2)` ([methods.md](docs/methods.md)) |
| **Arguments** | `<cccc/arguments.h>`: `f(1, .c = 3)` and `int b @default(41)` ([arguments.md](docs/arguments.md)) |
| **Constructors** | `<cccc/constructors.h>`: `Vec2(3, .y = 4)`, `int y = 0;` in a struct and `@ctor` ([constructors.md](docs/constructors.md)) |
| **`new` and `delete`** | `<cccc/new.h>`: `new Vec2(3, 4)` on the heap, and `delete v`, which calls `destroy` ([new.md](docs/new.md)) |
| **Generated functions** | `<cccc/derive.h>`: `@equals`, `@hash`, `@compare`, `@dump`, `@clone` and `@destroy` write `==`, a hash, `<`, printing, copying and freeing from a struct's members, `@json` and `@text` write a struct out and read it back, `@accessors` and `@validate` guard its members, and `@to_string` and `@bitflags` name enum constants ([derive.md](docs/derive.md)) |
| **Checked pointers** | `@single`, `@array`, `@ntarray` and `@count(n)` bound pointers and arrays, checked at run time in the VM and in native builds ([checked-pointers.md](docs/checked-pointers.md)) |
| **Borrow checker** | Finds use after free, double free and leaks when compiling, and `@borrowed` code refuses what cannot be proven ([borrow.md](docs/borrow.md)) |
| **safe-c marks** | `<cccc/safec.h>` checks code marked for safe-c: `__counted_by(n)`, `_Owned`, `_Nullable` and more ([safec.md](docs/safec.md)) |
| **C23 and extensions** | C89 through C23, GNU and MS extensions ([coverage.md](docs/coverage.md)) |
| **Decimal floating point** | `_Decimal32/64/128` parse, type-check and lower to a native build/`--emit=expanded` output; the VM does not run them |

### Tooling

| Feature | Details |
|---|---|
| **Testing** | `[[cccc::test]]` and `Assert*` in the same file as `main()`, TAP output ([testing.md](docs/testing.md)) |
| **Build system** | `cccc build` scripts written in C, with targets, profiles, cross-compilation and caching ([build.md](docs/build.md)) |
| **Debugger** | GDB-like breakpoints, watchpoints, edit-and-continue, debug-on-crash ([debugger.md](docs/debugger.md)) |
| **REPL** | Declarations persist across the session; expressions print a typed result ([repl.md](docs/repl.md)) |
| **Watch** | `--watch` reloads a program or rebuilds on save ([watch.md](docs/watch.md)) |
| **Config files** | `.cccc.toml` with a trust prompt ([config.md](docs/config.md)) |
| **Warnings** | gcc/clang-style `-W` categories and `-Werror` ([warnings.md](docs/warnings.md)) |
| **URL includes** | `#include <https://...>` and `#embed <https://...>`, opt-in ([headers-native.md](docs/headers-native.md)) |
| **JSON reflection** | `--emit=decls` dumps declarations for FFI wrapper generators |

### Runtime

| Feature | Details |
|---|---|
| **VM heap** | `malloc`/`free` on a VM-managed heap with double-free detection and `alloca`/VLA reclamation ([vm-heap.md](docs/vm-heap.md)) |
| **VM safety** | `-0`..`-3` and `--safety=` turn on bounds, use-after-free, dangling-pointer, uninitialised-read, overflow, canary, leak, type and control-flow checks; `--test-run` smoke-tests a program before a native build ([safety.md](docs/safety.md)) |
| **Thread checks** | Double-lock, lock-order, data-race and mixed atomic access diagnostics with `-fthread-safety` ([threading.md](docs/threading.md#race-and-deadlock-checks)) |
| **Sandboxing** | `--sandbox` and comptime policy for untrusted code ([security.md](docs/security.md), [comptime-policy.md](docs/comptime-policy.md)) |

### Output

| Feature | Details |
|---|---|
| **Lowering to C** | a native build lowers the program to portable C and builds it with a host compiler; `--emit=expanded` and `--emit=lowered` write the C out ([native.md](docs/native.md)) |
| **Source maps** | JSON export for IDE integrations ([debugger-source-map.md](docs/debugger-source-map.md)) |

## Getting started

Install `cccc`, build a C file, and pick a command.

### Install

Download a release build from [github.com/takeiteasy/cccc/releases](https://github.com/takeiteasy/cccc/releases), or build from source (needs a C compiler and `make`):

```sh
git clone --recurse-submodules https://github.com/takeiteasy/cccc
cd cccc && make        # produces ./cccc
```

Supported: macOS (aarch64) and Linux (aarch64, x86_64). See [install.md](docs/install.md) for optional dependencies.

### Build and run a file

`cccc file.c` is a `cc` drop-in: it builds a native executable with the host compiler (`./a.out`, or `-o`). `cccc run file.c` compiles to bytecode and runs `main()` on the built-in VM; the process exit code is `main`'s return value.

```c
#include <stdio.h>
int main(void) { puts("hello"); return 0; }
```

```sh
./cccc run hello.c            # hello, on the VM
./cccc hello.c && ./a.out     # hello, native
```

### Commands

| Command | What happens |
|---|---|
| `cccc file.c` | `compile` by default; a config file can change it to `run` or `debug` ([config.md](docs/config.md#default-command)) |
| `cccc compile file.c` | Build a native executable with `cc` ([native.md](docs/native.md)) |
| `cccc run file.c` | Run `main()` on the VM |
| `cccc debug file.c` | Run under the debugger ([debugger.md](docs/debugger.md)) |
| `cccc build file.c` | Run the `@build` recipes, or a build script's `main` ([build.md](docs/build.md)) |
| `cccc repl` | Interactive prompt ([repl.md](docs/repl.md)) |

All of them work on the same file: tests, build recipes and `main()` live side by side.

`--testing` is a flag, not a command: `cccc --testing file.c` runs the `[[cccc::test]]` functions ([testing.md](docs/testing.md)), and next to a compile, `run`, `debug` or `build` it runs them first (`cccc --testing file.c -o app` builds only if the tests pass). [cli.md](docs/cli.md) lists every option.

### Compile-time code

A function marked `[[cccc::comptime]]` is ordinary C that runs *while compiling*. Call sites can be rewritten, and whole declarations generated. See [macros.md](docs/macros.md).

### Next

| To... | Read |
|---|---|
| Write tests | [testing.md](docs/testing.md) |
| Replace `make` for your project | [build.md](docs/build.md) |
| Every command and option | [cli.md](docs/cli.md) |
| Explore interactively | [repl.md](docs/repl.md), [debugger.md](docs/debugger.md) |
| Set defaults per project | [config.md](docs/config.md) |

## Documentation

Each guide covers one topic. Hub pages (marked *hub*) link to their sub-pages.

**Start here**

| Guide | Covers |
|---|---|
| [getting-started.md](docs/getting-started.md) | Install, first build, and the subcommands |
| [features.md](docs/features.md) | What CCCC does, one line per feature |
| [install.md](docs/install.md) | Building `cccc` from source: dependencies, `make`, `CCCC_HAS_*` options |
| [cli.md](docs/cli.md) | Subcommands, output modes, cc letters, VM-only options |
| [cc-driver.md](docs/cc-driver.md) | `tools/cccc-cc`: building a Makefile project with `CC=` set to cccc |
| [config.md](docs/config.md) | `.cccc.toml` files, the trust prompt, pinning an approval by hash |

**Compile-time macros**

| Guide | Covers |
|---|---|
| [macros.md](docs/macros.md) | *hub* — `[[cccc::comptime]]` functions, the return model, AST building and quoting |
| [macros-headers.md](docs/macros-headers.md) | The comptime headers (`<cccc/reflection.h>` and its parts) |
| [macros-syntax.md](docs/macros-syntax.md) | Syntax macros: pattern and cursor forms |
| [macros-syntax-repeat.md](docs/macros-syntax-repeat.md) | Repeated and optional groups in syntax macros and token quotes |
| [macros-readers.md](docs/macros-readers.md) | Readers: raw text or files to C |
| [macros-pragmas.md](docs/macros-pragmas.md) | Pragma handlers and the built-in pragmas |
| [macros-regions.md](docs/macros-regions.md) | Named regions of source |
| [macros-operators.md](docs/macros-operators.md) | Custom operator spellings and `<=>` |
| [driver.md](docs/driver.md) | Compiling and running other programs from comptime code |
| [comptime-policy.md](docs/comptime-policy.md) | What comptime code may call, and `--comptime-allow` |
| [comptime-limits.md](docs/comptime-limits.md) | Memory confinement and node-list checks for comptime code |
| [security.md](docs/security.md) | What runs or downloads while compiling, `--sandbox`, untrusted code |

**Testing and building**

| Guide | Covers |
|---|---|
| [testing.md](docs/testing.md) | *hub* — `[[cccc::test]]`, suites, assertions, hooks, filtering |
| [build.md](docs/build.md) | *hub* — `cccc build` scripts: targets, profiles, cross-compilation |
| [embedding.md](docs/embedding.md) | Linking the core into a host program: `cc_new`, `cc_compile_*`, `cc_call`, the minimal library |
| [watch.md](docs/watch.md) | `--watch`: reload a program or rebuild when a file is saved |
| [repl.md](docs/repl.md) | The interactive read-eval-print loop |
| [debugger.md](docs/debugger.md) | *hub* — the source-level debugger, crash handling, the source-map API |

**Runtime**

| Guide | Covers |
|---|---|
| [vm-heap.md](docs/vm-heap.md) | The VM heap, `alloca`/VLA reclamation, `-fno-vm-heap` |
| [ffi.md](docs/ffi.md) | `--ffi-allow`, `--ffi-deny`, `-fno-ffi`, FFI error handling |
| [ffi-callbacks.md](docs/ffi-callbacks.md) | Passing your functions to host libraries as callbacks |
| [safety.md](docs/safety.md) | *hub* — `-0`..`-3`, `--safety=`, `--test-run`, the detectors |
| [warnings.md](docs/warnings.md) | `-W` categories, `-Werror`, pragma suppression |
| [threading.md](docs/threading.md) | Threads, the global lock, `-fthread-safety`, `<threads.h>`, atomics |
| [threading-pthread.md](docs/threading-pthread.md) | `<pthread.h>` and `<sched.h>` |

**Native output and headers**

| Guide | Covers |
|---|---|
| [native.md](docs/native.md) | a native build: lowering to portable C and handing it to a host compiler |
| [headers.md](docs/headers.md) | *hub* — `#include` resolution, bundled and host headers |
| [vectors.md](docs/vectors.md) | `vector_size` types: operators, masks, casts |
| [cbmc.md](docs/cbmc.md) | `--emit=cbmc`: checking a program with a model checker |
| [inline-asm.md](docs/inline-asm.md) | Inline `asm` in the VM, `-fasm-passthru`, native hand-off |
| [borrow.md](docs/borrow.md) | Use after free, double free and leaks found when compiling |
| [borrow-lifetimes.md](docs/borrow-lifetimes.md) | Pointers that calls return or keep, and pointers to locals |
| [borrow-strict.md](docs/borrow-strict.md) | `@borrowed` code, and what it does not prove |
| [methods.md](docs/methods.md) | `v.len()` and `T.make()`: functions in structs, `@method`, `@static_method` |
| [arguments.md](docs/arguments.md) | `f(.b = 2)` and `int b @default(41)`: keyed arguments and parameter defaults |
| [constructors.md](docs/constructors.md) | `Vec2(3, 4)`, `int y = 0;` in a struct and `@ctor`: constructing structs and unions |
| [new.md](docs/new.md) | `new Vec2(3, 4)` and `delete v`: structs on the heap |
| [derive.md](docs/derive.md) | `@equals`, `@hash`, `@compare`, `@dump`, `@clone`, `@json` and others: functions generated from a struct's members |
| [derive-equality.md](docs/derive-equality.md) | What `==` and the hash of a struct cover |
| [derive-compare.md](docs/derive-compare.md) | `<` and `<=>` on structs, and sorting by chosen members |
| [derive-lifecycle.md](docs/derive-lifecycle.md) | `@clone` and `@destroy`: copying and freeing a struct with all it owns |
| [derive-accessors.md](docs/derive-accessors.md) | `@getters` and `@setters`: a function to read and to write each member |
| [derive-flags.md](docs/derive-flags.md) | `@bitflags`: enums whose constants are bits to combine |
| [derive-validate.md](docs/derive-validate.md) | `@range`, `@validate` and `@clamp`: keeping numbers in range |
| [derive-json.md](docs/derive-json.md) | `@to_json` and `@from_json`: a struct as JSON, and back |
| [derive-binary.md](docs/derive-binary.md) | `@serialize` and `@deserialize`: a struct as bytes, and back |
| [derive-text.md](docs/derive-text.md) | `@to_string` and `@from_string`: a struct as text, and back |
| [derive-enum.md](docs/derive-enum.md) | `@to_string` and `@from_string`: enum constants by name |
| [library-cost.md](docs/library-cost.md) | What the bundled libraries add to a program and to its compile time |
| [operators.md](docs/operators.md) | `a + b`, `a == b` and `m[i]` on structs: `@operator("+")` |
| [checked-pointers.md](docs/checked-pointers.md) | Bounds attributes and the runtime checks they add |
| [checked-pointers-arrays.md](docs/checked-pointers-arrays.md) | Checked arrays, their rows and terminators |
| [checked-pointers-interfaces.md](docs/checked-pointers-interfaces.md) | Checks at calls, returns and stores; bounds casts and `dynamic_check` |
| [checked-pointers-libc.md](docs/checked-pointers-libc.md) | libc calls checked without annotation; sizes from allocators |
| [checked-pointers-regions.md](docs/checked-pointers-regions.md) | Regions where only checked pointers and arrays are allowed |
| [safec.md](docs/safec.md) | safe-c's marks, `__counted_by(n)`, `_Owned` and others, checked by cccc |

**Reference**

| Guide | Covers |
|---|---|
| [attributes.md](docs/attributes.md) | *hub* — `__attribute__` and `[[...]]` support |
| [types.md](docs/types.md) | Type compatibility, `_Generic` |
| [coverage.md](docs/coverage.md) | C89–C23 and extension support table |
| [stdlib.md](docs/stdlib.md) | Standard-library (C23 headers) support table |
| [posix.md](docs/posix.md) | The bundled POSIX headers over the host's libc |
| [benchmarks.md](docs/benchmarks.md) | Compile speed and VM run speed against a host compiler |

**Contributing**

| Guide | Covers |
|---|---|
| [CONTRIBUTING.md](CONTRIBUTING.md) | **Start here**: picking a ticket, building, testing, style, pull requests |
| [architecture.md](docs/architecture.md) | Where the code is, and which part may use which |
| [extending.md](docs/extending.md) | What a new attribute, builtin, header, option or libc function needs |
| [test-infrastructure.md](docs/test-infrastructure.md) | Test layout, suites, loose tests and harnesses |
| [ci.md](docs/ci.md) | Per-architecture workflows and continuous integration |
| [releasing.md](docs/releasing.md) | Cutting a release: version stamping, tags, release automation |
| [fuzzing.md](docs/fuzzing.md) | Differential testing with random programs, AFL++ and libFuzzer |
| [proofs.md](docs/proofs.md) | Proving the core's integer logic with CBMC |
| [vm.md](docs/vm.md) | *hub* — VM architecture, encoding, execution model, opcode reference |
| [comptime-builtins.md](docs/comptime-builtins.md) | Declaring and registering comptime builtins |
| [macros-impl.md](docs/macros-impl.md) | Comptime visibility and forwarding rules |
| [native-impl.md](docs/native-impl.md) | Replayed includes, host-owned layouts, shared runtimes |

## Usage

```text
CCCC: Comprehensive C Compiler Companion
https://github.com/takeiteasy/cccc

Usage: ./cccc [options] file... [-- cc-args]

A bare invocation is a cc drop-in: it builds a native executable; --testing alone runs the tests, 'compile --testing' tests and then builds.

Commands:
  run      Run main() in the VM
  debug    Run main() under the interactive debugger
  build    Run a build script
  repl     Start an interactive read-eval-print loop
  compile  Build a native executable; --testing tests first

Options:
  -h, --help               Show this message
  --version                Print the version, host triple and features
  -I, --include-path DIR   Add DIR to the include path
  -L, --library-path DIR   Add DIR to the library search path
  -l, --library NAME       Link a dynamic library by name or path
  -D, --define NAME[=VAL]  Define a macro
  -U, --undef NAME         Undefine a macro
  --std=STD                C standard: c89, c99, c11, c17, c23 or a gnu
                           variant (default gnu23)
  -fms-extensions          A tagged struct with no member name is a member
  --prelude HEADER         #include "HEADER" ahead of each input (also
                           -include)
  --prelude-std HEADER     #include <HEADER> ahead of each input
  --plugin NAME|FILE       Load a comptime add-on
  --plugin-opt K=V         A value for the add-on's PluginOption("K")
  -fno-comptime            Skip the comptime phase
  -ffreestanding           No library functions for the program (-l still
                           links); not with --testing
  -fno-preprocess          Skip the preprocessor
  -fasm-passthru           Compile asm("...") with the host compiler and call
                           it over FFI
  -j, --json               Diagnostics and dumps as JSON
  -v, --verbose            Debug logging
  -e, --entry NAME         Entry-point function (default main)

Compile:
  -o, --out FILE      Output file (default ./a.out)
  -c, --compile       Write an object file and do not link
  -S, --assembly      Write host assembly
  --emit=KIND         Write to stdout instead: preprocessed, expanded, cbmc,
                      tokens, ast or decls; lowered writes lowered C to -o
                      (default ./a.gen.c)
  --deps-file=PATH    Write a make-style dependency rule for a compile or
                      --emit=expanded/lowered
  --test-run[=LEVEL]  Run the program under the VM first (none, basic,
                      standard or max, or 0-3); compile only if it runs clean
  -- WORDS            Words after -- go last on the host cc line (-O2, -g, -s,
                      -framework X, an object)

Run:
  --vm-profile         Count executed opcodes and print a report
  --no-debug-on-crash  Do not drop into the debugger on a crash

Test (--testing):
  -t, --testing      Run the [[cccc::test]] functions; with a compile, run or
                     build, run them first and stop if one fails
  --native           Build the test harness with CCCC_NATIVE_CC and run the
                     binary; words after -- go to the host cc
  --test=GLOB        Run only tests whose name matches GLOB
  --test-suite=NAME  Run NAME and its sub-suites (a glob switches to fnmatch)
  --list-tests       List test names without running
  --fail-fast        Stop after the first failing test
  --test-timeout=N   Per-test timeout in seconds, 0 for none (a test's timeout
                     = ms overrides it)
  --test-format=FMT  Result format: tap (default), plain or json

Warnings:
  -Wall, -Wextra         Common and extra warning categories
  -W<name>, -Wno-<name>  Enable or disable one category
  -w, --no-warnings      Silence every warning
  --list-warnings        Print the -W names, one per line
  --Werror               Treat enabled warnings as errors
  -Werror=<name>         Promote one category
  -Wno-error=<name>      Do not promote one category
  -n, --max-errors=N     Cap diagnostics at N (default 20)

Preprocessor:
  --embed-limit=SIZE         #embed size warning limit (default 10MB)
  --embed-hard-limit         Make that limit an error
  --macro-recursion-limit=N  Comptime macro recursion depth (default 256, 0
                             unlimited)

Safety (run, debug, --testing):
  -0 .. -3           Safety level: none, basic, standard, max
  --safety=LIST      Detectors added to the level, -NAME removes one
                     (docs/safety.md)
  -fno-vm-heap       Use the host allocator, not the VM heap
  -fthread-safety    Race and lock-order diagnostics
  -ftrap-fp-divzero  Abort on float division by zero

FFI and capabilities:
  --ffi-allow=LIST       Allow only these native functions
  --ffi-deny=LIST        Deny these native functions
  -fno-ffi               Block every native call
  --ffi-errors-fatal     Abort on an FFI policy violation
  --ffi-type-checking    Check registered FFI call arity
  --comptime-allow=LIST  Grant comptime fs, process, dlopen, thread or all
  --sandbox              Confine the process: no network, writes to output and
                         temp only
  --sandbox-read PATH    Let --sandbox read PATH too
  --sandbox-exec PATH    Let --sandbox run PATH too

URL includes:
  --allow-url            Download uncached #include/#embed <https://...>
  --url-cache-dir DIR    Directory for cached fetches
  --url-cache-clear      Clear the cache and exit
  --url-timeout=SECONDS  Fetch timeout (default 30)
  --url-max-size=SIZE    Largest fetched payload (default 10MB)

Configuration (docs/config.md):
  --no-config            Ignore config.toml and .cccc.toml
  --show-config          Print the config files read and what they add
  --trust[=PATH]         Approve a project .cccc.toml's grants
  --untrust[=PATH]       Withdraw that approval
  --trust-hash[=on|off]  With --trust: pin the file by SHA-256

Run './cccc COMMAND -h' for the options of one command.

Example:
  ./cccc -I include -D DEBUG -o prog prog.c -- -O2
```

## Credits

Third-party license notices: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This project builds on [chibicc](https://github.com/rui314/chibicc) for the C frontend and on ideas from [c4](https://github.com/rswier/c4) / [write-a-C-interpreter](https://github.com/lotabout/write-a-C-interpreter) for the VM-oriented execution model (You can run [test_c4](tests/test_c4.c) inside cccc by running `./cccc tests/test_c4.c -- tests/test_fortytwo.c`).

[stb_sprintf.h](https://github.com/nothings/stb_sprintf) is used as a base for C23 compliant `*printf` functions.

`--watch` uses [dmon](https://github.com/septag/dmon) by Sepehr Taghdisian (BSD 2-clause), vendored as `vendor/dmon.h`.

Config files are parsed with [tomlc17](https://github.com/cktan/tomlc17) by CK Tan (MIT), vendored as `vendor/tomlc17.c`.

Pinning a trusted config by hash uses the SHA-256 from [libscrypt](https://github.com/technion/libscrypt) by Colin Percival (BSD 2-clause), reduced to the digest in `src/cccc/sha256.c`.

Host C crash backtraces use [libbacktrace](https://github.com/ianlancetaylor/libbacktrace) by Ian Lance Taylor (BSD 3-clause), a git submodule in `vendor/libbacktrace`.

Native FFI calls use [libffi](https://github.com/libffi/libffi) by Anthony Green and others (MIT), vendored in `vendor/libffi`. The REPL line editor is [linenoise](https://github.com/antirez/linenoise) by Salvatore Sanfilippo and Pieter Noordhuis (BSD 2-clause), vendored as `vendor/linenoise.c`. URL includes optionally link [libcurl](https://curl.se/libcurl/) by Daniel Stenberg.

## License

Programs you build with cccc are yours to license as you like: the [Built Program Exception](LICENSE-EXCEPTION.md) covers the parts of cccc inside them. An application that embeds cccc's library follows the GPL.

```text
cccc

Copyright (C) 2025 George Watson

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <https://www.gnu.org/licenses/>.
```
