# Design: a C23 core with comptime on top

cccc is standard C23 plus comptime, built from a small core and a comptime layer. Features beyond that are libraries on the extension points, tracked as GitHub issues on `takeiteasy/cccc`.

## Shape

| Layer | Contents |
|---|---|
| **Core** (`src/core/`, `src/stdlib/`) | Preprocessor, C23 parser and type checker, VM, codegen and optimiser, VM safety (detectors, `-0`..`-3`), lowering (`-c=native`, `-m`, `-c=generated`), standard runtime, debugger engine (breakpoints, watchpoints, stepping, frame operations, fault stops) behind hooks. Exposes seams; knows nothing about comptime features |
| **cccc** (`src/cccc/`) | Comptime engine and builtins, test mode, tooling (REPL, watch, reload, debugger UI as `cccc debug`, config, sandbox, URL includes, fuzzing), the build runner |

The core reaches comptime only through parse-site hooks and a "run this bytecode" entry; the debugger engine reports through a hook struct that cccc's UI registers, so conditions and `fix` keep macros and comptime. The core builds as its own static library without cccc's include path, and `tests/smoke/core_seam.sh` fails when a core object references a cccc symbol. A minimal build (`make lib MINIMAL=1`) leaves out the lowering serializer, VM safety, the debugger engine and libbacktrace.

## Language

| Feature | Status |
|---|---|
| C89–C23 | Supported |
| Comptime, reflection, `Quote()` | Supported; the API is the `<cccc/reflection.h>` umbrella over `<cccc/comptime/*.h>` |
| `@name` | Shorthand for `[[...]]`: standard attribute names stay unqualified, others become `[[cccc::name]]`, `@ns::x` is `[[ns::x]]` |
| `^^name` | `__cccc_reflect(name)`, built into the core |
| Token quotes, readers, syntax macros, operator, attribute and pragma definitions | Supported as comptime extension points |
| Directive routes (`@comptime #include`, ...) | Not supported. Comptime-only includes go in `#pragma cccc comptime begin`/`end`, emitted ones in `#pragma cccc emit begin`/`end`, mode gates use `__CCCC_BUILD_MODE__`/`__CCCC_TEST_MODE__`. `#pragma cccc shared begin`/`end` sends an include or extra input to runtime code too |
| `#pragma cccc` set | `comptime`, `emit`, `shared`, `suite`, `link`, `diagnostic`, `reader`, `config` built in; user pragma definitions on top |
| Statement expressions, labels as values, inline asm, case ranges, `int a[0]`, empty structs | Supported; inline asm is a no-op with a warning in the VM unless `-A/--asm-passthru` compiles it with the host cc |
| Nested functions, Apple blocks, the few MS extensions | Supported |
| SIMD vectors | `vector_size` operators are lowered to the host compiler's; the VM has only the layout. `ext_vector_type`, `neon_vector_type` and `neon_polyvector_type` are errors |
| `__builtin_*`, `__atomic_*`, `__sync_*` | Only what the bundled headers and C23 need |
| Attributes | C23 standard, layout, and the GNU ones cccc implements (`cleanup`, `constructor`/`destructor`, `format`, `nonnull`, `returns_nonnull`, `sentinel`, `warn_unused_result`, `alloc_size`, `malloc`, `error`/`warning`, `unavailable`, `designated_init`, `weak`, `alias`, `mode`, `transparent_union`, `may_alias`); the rest are recognized, kept in lowered C and ignored by the VM |
| C operators on structs | A core table filled by `[[cccc::operator("+")]]`, turned on by `<cccc/operators.h>`; exact operands first, then one conversion. In a struct body, `struct_functions` in `<cccc/methods.h>` writes the attribute |
| Methods, `T.f()` | A library, `<cccc/methods.h>`, on member hooks, `struct_functions` and token attribute arguments |
| Keyed arguments, `@default` | A library, `<cccc/arguments.h>`, that turns on matching and filling in the call parser (`src/core/call_args.c`) |
| `T(...)`, member defaults, `@ctor` | A library, `<cccc/constructors.h>`, that turns on recognising and filling in `T(...)` in the parser (`src/core/construct.c`); `RegisterConstructor` names the function it calls |
| `new`, `delete` | A library, `<cccc/new.h>`: two comptime functions bound to words as prefix operators |
| `@equals`, `@hash`, `@compare`, `@dump`, `@clone`, `@destroy`, `@accessors`, `@range`, `@validate`, `@clamp`, `@to_string` and `@bitflags` on enums | A library, `<cccc/derive.h>`: attribute handlers that walk the members (`derive/common.h`) and publish weak functions |
| Templates, function overloading, `_Array_ptr<T>` spellings, kernels, OpenCL, OpenMP | Not supported |

## Numeric types

A type the VM does not run is understood and lowered: it parses, type-checks and lowers to C, and running it in the VM is a clear error.

| Type | VM | Lowered |
|---|---|---|
| `_BitInt` ≤ 128, `__int128` | Runs (host `__int128`) | Yes |
| `_BitInt` > 128 | Refused | Yes; the host computes |
| `_Decimal32/64/128` | Refused | Yes (gcc on Linux only) |
| `_Complex`, `_Float16` | Runs | Yes |

Constant folding covers integers up to 128 bits. Wider and decimal constant expressions are lowered as written; an integer constant expression that needs such a value (array size, `case`, `static_assert`) is an error.

## Runtime, backends and tooling

| Area | Status |
|---|---|
| Whole programs in the VM | Standard C only |
| POSIX | Bundled headers over host libc: `unistd.h`, `fcntl.h`, `dirent.h`, `spawn.h`, `sys/{types,stat,wait}.h` and the POSIX extras of the C23 headers; `ftw.h`, `glob.h`, `search.h` and `pthread.h`; more are added when needed. Calls that take guest callbacks run through FFI callbacks; `fork` and async signal delivery are not supported. `--posix-emulation` is gone; the `LC_*` locale translation stays |
| `<threads.h>`, `<stdatomic.h>` | The guest sees C11 threads; the VM implements them on host pthreads |
| Locale and wide characters | Forwarded to host libc |
| Generic FFI to host libraries | Supported, including guest `<dlfcn.h>` (`dlopen`, `dlsym`, `dlclose`, `dlerror`) |
| VM safety (`-0`..`-3`, `--safety=`, `--test-run`) | Built into the core VM; checks run in the VM only, `-c=native` output carries none |
| VM heap (`-V`), `-fthread-safety`, `--trap-fp-divzero` | Supported |
| `-c=native`, `-m`, `-c=generated` | One portable dialect (C23 plus the supported GNU subset). A bare `cccc file.c` builds natively, `cccc run` runs in the VM |
| `--output-compiler`, `--emit-cccc`, `--use-system-headers`, `--sysroot`, `-F`/`--iframework`, `-i`/`--isystem` | Not supported |
| Test mode (`[[cccc::test]]`) | Built into cccc; not a library |
| `cccc build` | Built into cccc as host natives; a guest-C rewrite is #315 |
| Debugger, REPL, watch, reload, source maps | Supported |
| Config and trust, sandbox and comptime policy, URL includes (`CCCC_HAS_CURL`), fuzzing, libbacktrace crash traces | Supported |
| `-W` warnings, `--ffi-decls`, cc drop-in flags (`tools/cccc-cc`) | Supported |
| Platforms | macOS arm64, Linux arm64 and x86_64 |
