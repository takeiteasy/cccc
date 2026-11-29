# Lean plan: a C23 core with comptime on top

**Status: m0 planned; no work started.** Branch `lean`, pushed to `origin` and `mirror`. Tickets are GitHub issues on `takeiteasy/cccc`; trunk's sr.ht tickets move to GitHub when `lean` merges into trunk. If the fork fails, trunk continues unchanged.

`lean` cuts cccc down to standard C23 plus comptime, then rebuilds the extensions as comptime libraries on a small set of extension points. Old trunk is the reference implementation for everything that comes back.

| Milestone | Goal | Page |
|---|---|---|
| **m0** | Cut down: every feature outside the kept set removed, core suites green | [PLAN-m0.md](PLAN-m0.md) |
| **m1** | Extension points: passes, hooks, syntax macros, readers, operator definitions, driver API; core/cccc boundary enforced | [m1](#m1-extension-points) |
| **m2+** | Rebuild the cut features as comptime libraries | [m2+](#m2-libraries) |

## Shape of the result

| Layer | Contents |
|---|---|
| **Core** (`src/core/`) | Preprocessor, C23 parser and type checker, VM, codegen and optimiser, lowering (`-c=native`, `-m`, `-c=generated`), standard runtime, debugger's VM side. Exposes seams; knows nothing about comptime features |
| **cccc** (`src/cccc/`) | Comptime engine and builtins, test mode, tooling (REPL, watch, reload, debugger UI, config, sandbox, URL includes, fuzzing), and the libraries rebuilt in m2+ |

The comptime engine lives in cccc: the core offers mid-parse callbacks and a "run this bytecode" entry. m0 sorts files into the two directories while cutting; m1 makes the core its own library target with an include-direction check. A separate repository is decided after m1.

## Decisions

### Language

| Feature | m0 | Returns as |
|---|---|---|
| C89–C23 | Kept | — |
| Comptime, reflection, `Quote()` | Kept; API pruned in m0, redesigned in m1 | — |
| `@name` shorthand | Cut; `[[cccc::name]]` only | Syntax macro (m1) |
| `^^name` | Becomes the keyword builtin `__cccc_reflect(name)` | Prefix operator definition (m1) |
| Backtick templates | Cut | Reader (m1) |
| Directive routes (`@comptime`, `@shared`, `@emit`, `@build`, `@test` on `#include`, `#define`, `#ifdef`, ...) | Cut for good. Comptime-only includes go in `#pragma cccc comptime begin`/`end`, emitted ones in `#pragma cccc emit begin`/`end`, mode gates use `__CCCC_BUILD_MODE__`/`__CCCC_TEST_MODE__`. File-scope macros are visible to comptime; `#pragma cccc shared begin`/`end` sends an include in a comptime block or extra input to runtime code too | — |
| `#pragma cccc` set | Kept built in: `comptime`, `emit`, `shared`, `suite`, `config`, `link` (`checked` goes with checked pointers) | Pragma definitions (m1); all but `comptime` move to libraries (m2+) |
| Templates, `@specialize`, packs | Cut | Hooks + passes (m2+) |
| Methods, `[[cccc::operator]]`, struct-body forms, `<=>` | Cut | Hooks, operator definitions, syntax macros (m2+) |
| `T.f()`, `T(args)`, keyed args, `@ctor`/`@default` | Cut | Syntax macros + hooks (m2+) |
| Clang overloading (`overloadable`, `enable_if`, `diagnose_if`, `pass_object_size`) | Cut | Hooks (m2+) |
| Derive, `json.h`, `text.h` | Cut | Comptime library (m2+) |
| Checked pointers | Cut | Comptime library on passes (m2+) |
| Kernels, OpenCL, OpenMP | Cut | — |
| Statement expressions, labels as values, inline asm, case ranges, `int a[0]`, empty structs | Kept (inline asm: understood and lowered, the VM refuses) | — |
| Nested functions | Kept | — |
| MS extensions | The few that exist are kept | — |
| Apple blocks | Cut | Syntax macro / comptime (m2+) |
| SIMD vectors | Cut; `vector_size` and friends are errors | — |
| `__builtin_*`, `__atomic_*`, `__sync_*` | Only what the kept headers and C23 need | — |
| Attributes | C23 standard + layout ones; unknown ones dropped | Pass-through to lowered output (m1) |

### Numeric types

A type the VM does not run is **understood and lowered**: it parses, type-checks and lowers to C, and running it in the VM is a clear error.

| Type | VM | Lowered |
|---|---|---|
| `_BitInt` ≤ 128, `__int128` | Runs (host `__int128`) | Yes |
| `_BitInt` > 128 | Refused | Yes; the host computes |
| `_Decimal32/64/128` | Refused; Intel BID removed | Yes (gcc on Linux only) |
| `_Complex`, `_Float16` | Runs | Yes |

Constant folding covers integers up to 128 bits. Wider and decimal constant expressions are lowered as written; an integer constant expression that needs such a value (array size, `case`, `static_assert`) is an error.

### Runtime, backends and tooling

| Area | m0 |
|---|---|
| Whole programs in the VM | Kept, standard C only |
| POSIX library, `--posix-emulation`, canonical numbering (`_SC_*`, `_PC_*`, `SCHED_*`, `POLL*`) | Cut; the `LC_*` locale translation stays |
| `<threads.h>`, `<stdatomic.h>` | Kept. The guest sees C11 threads; the VM implements them on host pthreads (macOS has no `<threads.h>`) |
| Locale and wide characters | Kept, forwarded to host libc |
| Generic FFI to host libraries | Kept, including guest `<dlfcn.h>` (`dlopen`, `dlsym`, `dlclose`, `dlerror`) as the one POSIX exception |
| Headers | Pruned to the C23 set in m0; rewritten fresh in m1 |
| VM safety (`-0`..`-3`, detectors, canaries, CFI) | Cut; bounds, overflow and heap tracking return as passes (m2+); stack-dangling, uninitialised reads and CFI are left to host sanitizers |
| Optimiser | Kept; safety-only paths pruned |
| `-c=native`, `-m`, `-c=generated` | Kept; one portable dialect (C23 + kept GNU subset) |
| `--output-compiler`, per-compiler masks, `-E` re-spelling | Cut; gcc/clang layer returns as a `--use` library (m2+) |
| `--use-system-headers`, `--sysroot`, fortify `_chk` builtins, libc bounds table | Cut |
| Test mode (`[[cccc::test]]`) | Built in for m0; becomes a comptime library (m1) |
| `--build` | Frozen scaffolding: it runs the suites, CI and benchmarks until the m1 build library replaces it |
| Debugger, REPL, watch, reload, source maps | Kept |
| Config + trust, sandbox + comptime policy, URL includes, fuzzing | Kept |
| `-W` warnings, `--ffi-decls`, cc drop-in flags | Kept |
| Self-hosting | After m0, once a POSIX header layer or host-header parsing exists |
| Platforms | macOS arm64, Linux arm64 and x86_64 |

## m1: extension points

| Item | Notes |
|---|---|
| Shared call checker | Parsed and built code checked by one function (P1a of `docs/PLAN-hooks.md` at `bf1220f1`) |
| Typed passes | Rewrite a typed function body or the whole unit after checking |
| Parse-site hooks | The parser calls comptime for a construct it cannot resolve (`docs/PLAN-hooks.md` at `bf1220f1`) |
| Syntax macros and readers | Tokens in, tokens out; raw text in |
| Operator definitions | Infix and prefix, with a precedence; `^^` and `<=>` are the first users |
| Namespaced attribute definitions | Handlers keyed by namespace and name, `[[cccc::comptime(attribute("ns", "name"))]]` for `[[ns::name]]`, so libraries cannot collide with each other or with built-ins; today's lookup (`find_attribute_macro`) matches the bare name only |
| Pragma definitions | `[[cccc::comptime(pragma("ns", "name"))]]` handlers for line pragmas and `begin`/`end` blocks, defined before use; `_Pragma` works through them |
| Driver API | `CompileFile`, `AddPass`, `RunVM`, `RunNative`, `Spawn` |
| CLI for libraries | Subcommands own their argv (`cccc test`, `cccc build`); add-ons load with `--use=lib` and read `-X key=value`. Project commands in `.cccc.toml` are trust class |
| Comptime API redesign | Around passes and hooks |
| Test mode and build as libraries | Test mode as an `after_unit` pass; `--build` scaffolding removed once `cccc build` runs `build.c` |
| Test suite rewrite | The suites rewritten on the comptime test library |
| Threading rework | The VM's thread support rebuilt around the C11 `<threads.h>` model |
| Core/cccc boundary | Core library target and include-direction check |
| Header rewrite | Fresh C23 set matching each host's ABI |
| Attribute pass-through | Opaque slots for unknown attributes, `__declspec`, asm labels, pragmas |

## m2+: libraries

Rebuilt on m1, roughly in order: methods and operators, derive, templates, safety passes, checked pointers, overloading, blocks, the gcc/clang layer, a `dec64`/`dec128` library type, self-hosting. Then: decide on a separate core repository, merge `lean` into trunk, migrate the sr.ht tickets. Trunk's tracking ticket (sr.ht #2178) stays open until the merge.

## Open questions

| Question | Options |
|---|---|
| When to rewrite the preprocessor, parser and AST | Decided per subsystem by the size of the rewrite: small ones during m1 alongside the seams, large ones after m1 |
| Readers and the preprocessor | Before or after preprocessing; how a reader's text ends |
| Default namespace for attribute definitions | Require one (C23 reserves unprefixed names for the standard) · default to `cccc` · default to the library's own |
| Diagnostics on lowered output | `#line` mapping, or cccc's own checks |
