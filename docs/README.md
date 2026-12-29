# CCCC documentation

Each guide covers one topic. Hub pages (marked *hub*) link to their sub-pages.

**Start here**

| Guide | Covers |
|---|---|
| [getting-started.md](getting-started.md) | Install, first build, and the subcommands |
| [features.md](features.md) | What CCCC does, one line per feature |
| [install.md](install.md) | Building `cccc` from source: dependencies, `make`, `CCCC_HAS_*` options |
| [cli.md](cli.md) | Subcommands, output modes, cc letters, VM-only options |
| [cc-driver.md](cc-driver.md) | `tools/cccc-cc`: building a Makefile project with `CC=` set to cccc |
| [config.md](config.md) | `.cccc.toml` files, the trust prompt, pinning an approval by hash |

**Compile-time macros**

| Guide | Covers |
|---|---|
| [macros.md](macros.md) | *hub* — `[[cccc::comptime]]` functions, the return model, AST building and quoting |
| [macros-headers.md](macros-headers.md) | The comptime headers (`<cccc/reflection.h>` and its parts) |
| [macros-syntax.md](macros-syntax.md) | Syntax macros: pattern and cursor forms |
| [macros-syntax-repeat.md](macros-syntax-repeat.md) | Repeated and optional groups in syntax macros and token quotes |
| [macros-readers.md](macros-readers.md) | Readers: raw text or files to C |
| [macros-pragmas.md](macros-pragmas.md) | Pragma handlers and the built-in pragmas |
| [macros-regions.md](macros-regions.md) | Named regions of source |
| [macros-operators.md](macros-operators.md) | Custom operator spellings and `<=>` |
| [driver.md](driver.md) | Compiling and running other programs from comptime code |
| [comptime-policy.md](comptime-policy.md) | What comptime code may call, and `--comptime-allow` |
| [comptime-limits.md](comptime-limits.md) | Memory confinement and node-list checks for comptime code |
| [security.md](security.md) | What runs or downloads while compiling, `--sandbox`, untrusted code |

**Testing and building**

| Guide | Covers |
|---|---|
| [testing.md](testing.md) | *hub* — `[[cccc::test]]`, suites, assertions, hooks, filtering |
| [build.md](build.md) | *hub* — `cccc build` scripts: targets, profiles, cross-compilation |
| [embedding.md](embedding.md) | Linking the core into a host program: `cc_new`, `cc_compile_*`, `cc_call`, the minimal library |
| [watch.md](watch.md) | `--watch`: reload a program or rebuild when a file is saved |
| [repl.md](repl.md) | The interactive read-eval-print loop |
| [debugger.md](debugger.md) | *hub* — the source-level debugger, crash handling, the source-map API |

**Runtime**

| Guide | Covers |
|---|---|
| [vm-heap.md](vm-heap.md) | The VM heap, `alloca`/VLA reclamation, `-fno-vm-heap` |
| [ffi.md](ffi.md) | `--ffi-allow`, `--ffi-deny`, `-fno-ffi`, FFI error handling |
| [ffi-callbacks.md](ffi-callbacks.md) | Passing your functions to host libraries as callbacks |
| [safety.md](safety.md) | *hub* — `-0`..`-3`, `--safety=`, `--test-run`, the detectors |
| [warnings.md](warnings.md) | `-W` categories, `-Werror`, pragma suppression |
| [threading.md](threading.md) | Threads, the global lock, `-fthread-safety`, `<threads.h>`, atomics |
| [threading-pthread.md](threading-pthread.md) | `<pthread.h>` and `<sched.h>` |

**Native output and headers**

| Guide | Covers |
|---|---|
| [native.md](native.md) | a native build: lowering to portable C and handing it to a host compiler |
| [headers.md](headers.md) | *hub* — `#include` resolution, bundled and host headers |
| [vectors.md](vectors.md) | `vector_size` types: operators, masks, casts |
| [cbmc.md](cbmc.md) | `--emit=cbmc`: checking a program with a model checker |
| [inline-asm.md](inline-asm.md) | Inline `asm` in the VM, `-fasm-passthru`, native hand-off |
| [borrow.md](borrow.md) | Use after free, double free and leaks found when compiling |
| [borrow-lifetimes.md](borrow-lifetimes.md) | Pointers that calls return or keep, and pointers to locals |
| [borrow-strict.md](borrow-strict.md) | `@borrowed` code, and what it does not prove |
| [methods.md](methods.md) | `v.len()` and `T.make()`: functions in structs, `@method`, `@static_method` |
| [arguments.md](arguments.md) | `f(.b = 2)` and `int b @default(41)`: keyed arguments and parameter defaults |
| [constructors.md](constructors.md) | `Vec2(3, 4)`, `int y = 0;` in a struct and `@ctor`: constructing structs and unions |
| [new.md](new.md) | `new Vec2(3, 4)` and `delete v`: structs on the heap |
| [derive.md](derive.md) | `@equals`, `@hash`, `@compare`, `@dump`, `@clone`, `@json` and others: functions generated from a struct's members |
| [derive-equality.md](derive-equality.md) | What `==` and the hash of a struct cover |
| [derive-compare.md](derive-compare.md) | `<` and `<=>` on structs, and sorting by chosen members |
| [derive-lifecycle.md](derive-lifecycle.md) | `@clone` and `@destroy`: copying and freeing a struct with all it owns |
| [derive-accessors.md](derive-accessors.md) | `@getters` and `@setters`: a function to read and to write each member |
| [derive-flags.md](derive-flags.md) | `@bitflags`: enums whose constants are bits to combine |
| [derive-validate.md](derive-validate.md) | `@range`, `@validate` and `@clamp`: keeping numbers in range |
| [derive-json.md](derive-json.md) | `@to_json` and `@from_json`: a struct as JSON, and back |
| [derive-binary.md](derive-binary.md) | `@serialize` and `@deserialize`: a struct as bytes, and back |
| [derive-text.md](derive-text.md) | `@to_string` and `@from_string`: a struct as text, and back |
| [derive-enum.md](derive-enum.md) | `@to_string` and `@from_string`: enum constants by name |
| [library-cost.md](library-cost.md) | What the bundled libraries add to a program and to its compile time |
| [operators.md](operators.md) | `a + b`, `a == b` and `m[i]` on structs: `@operator("+")` |
| [checked-pointers.md](checked-pointers.md) | Bounds attributes and the runtime checks they add |
| [checked-pointers-arrays.md](checked-pointers-arrays.md) | Checked arrays, their rows and terminators |
| [checked-pointers-interfaces.md](checked-pointers-interfaces.md) | Checks at calls, returns and stores; bounds casts and `dynamic_check` |
| [checked-pointers-libc.md](checked-pointers-libc.md) | libc calls checked without annotation; sizes from allocators |
| [checked-pointers-regions.md](checked-pointers-regions.md) | Regions where only checked pointers and arrays are allowed |
| [safec.md](safec.md) | safe-c's marks, `__counted_by(n)`, `_Owned` and others, checked by cccc |

**Reference**

| Guide | Covers |
|---|---|
| [attributes.md](attributes.md) | *hub* — `__attribute__` and `[[...]]` support |
| [types.md](types.md) | Type compatibility, `_Generic` |
| [coverage.md](coverage.md) | C89–C23 and extension support table |
| [stdlib.md](stdlib.md) | Standard-library (C23 headers) support table |
| [posix.md](posix.md) | The bundled POSIX headers over the host's libc |
| [benchmarks.md](benchmarks.md) | Compile speed and VM run speed against a host compiler |

**Contributing**

| Guide | Covers |
|---|---|
| [CONTRIBUTING.md](../CONTRIBUTING.md) | **Start here**: picking a ticket, building, testing, style, pull requests |
| [architecture.md](architecture.md) | Where the code is, and which part may use which |
| [extending.md](extending.md) | What a new attribute, builtin, header, option or libc function needs |
| [test-infrastructure.md](test-infrastructure.md) | Test layout, suites, loose tests and harnesses |
| [ci.md](ci.md) | Per-architecture workflows and continuous integration |
| [releasing.md](releasing.md) | Cutting a release: version stamping, tags, release automation |
| [fuzzing.md](fuzzing.md) | Differential testing with random programs, AFL++ and libFuzzer |
| [proofs.md](proofs.md) | Proving the core's integer logic with CBMC |
| [vm.md](vm.md) | *hub* — VM architecture, encoding, execution model, opcode reference |
| [comptime-builtins.md](comptime-builtins.md) | Declaring and registering comptime builtins |
| [macros-impl.md](macros-impl.md) | Comptime visibility and forwarding rules |
| [native-impl.md](native-impl.md) | Replayed includes, host-owned layouts, shared runtimes |
