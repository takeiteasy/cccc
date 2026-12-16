# Lean plan: a C23 core with comptime on top

**Status: m0 done; m1 in progress ([epic #43](https://github.com/takeiteasy/cccc/issues/43)).** Branch `lean`, pushed to `origin` and `mirror`. Tickets are GitHub issues on `takeiteasy/cccc`; trunk's sr.ht tickets move to GitHub when `lean` merges into trunk. If the fork fails, trunk continues unchanged.

`lean` cuts cccc down to standard C23 plus comptime, then rebuilds the extensions as comptime libraries on a small set of extension points. Old trunk is the reference implementation for everything that comes back.

| Milestone | Goal | Page |
|---|---|---|
| **m0** | Cut down: every feature outside the kept set removed, core suites green | [PLAN-m0.md](PLAN-m0.md) |
| **m1** | Extension points: passes, hooks, syntax macros, readers, operator definitions, driver API; an embeddable core with split headers and minimal builds | [PLAN-m1.md](PLAN-m1.md) |
| **m2+** | Rebuild the cut features as comptime libraries | [m2+](#m2-libraries) |

## Shape of the result

| Layer | Contents |
|---|---|
| **Core** (`src/core/`) | Preprocessor, C23 parser and type checker, VM, codegen and optimiser, VM safety (detectors, `-0`..`-3`), lowering (`-c=native`, `-m`, `-c=generated`), standard runtime, debugger engine (breakpoints, watchpoints, stepping, frame operations, fault stops) behind hooks. Exposes seams; knows nothing about comptime features |
| **cccc** (`src/cccc/`) | Comptime engine and builtins, test mode, tooling (REPL, watch, reload, debugger UI as `cccc debug`, config, sandbox, URL includes, fuzzing), and the libraries rebuilt in m2+ |

The comptime engine lives in cccc: the core offers mid-parse callbacks and a "run this bytecode" entry. The debugger is split the same way: the core stops the VM and reports through a hook struct, and cccc's UI registers the hooks, so conditions and `fix` keep macros and comptime. Both layers stay in one repository through m1; the core then moves to a repository of its own as a standalone C23 VM (m2+). The core is embeddable: m0 sorted files into the two directories, m1 splits the headers, builds the core as its own library with an include-direction check, and adds build-time options for minimal builds (the lowering serializer and VM safety are optional modules). Anything cccc needs from the core goes through the core's public API.

## Decisions

### Language

| Feature | m0 | Returns as |
|---|---|---|
| C89–C23 | Kept | — |
| Comptime, reflection, `Quote()` | Kept; API pruned in m0, redesigned in m1 | — |
| `@name` shorthand | Cut; `[[cccc::name]]` only | Core shorthand for `[[...]]` (m1 step 7) |
| `^^name` | Becomes the keyword builtin `__cccc_reflect(name)` | Prefix operator definition (m1) |
| Backtick templates | Cut | Token quotes and readers (m1 step 5); `Node *` templates are `Quote()` |
| Directive routes (`@comptime`, `@shared`, `@emit`, `@build`, `@test` on `#include`, `#define`, `#ifdef`, ...) | Cut for good. Comptime-only includes go in `#pragma cccc comptime begin`/`end`, emitted ones in `#pragma cccc emit begin`/`end`, mode gates use `__CCCC_BUILD_MODE__`/`__CCCC_TEST_MODE__`. File-scope macros are visible to comptime; `#pragma cccc shared begin`/`end` sends an include in a comptime block or extra input to runtime code too | — |
| `#pragma cccc` set | Kept built in: `comptime`, `emit`, `shared`, `suite`, `link`, `diagnostic`, `reader` (`checked` goes with checked pointers); `config` returns with safety (m1 step 11) | Pragma definitions (m1); all but `comptime` move to libraries (m2+) |
| Templates, `@specialize`, packs | Cut | Hooks + passes (m2+) |
| Methods, `[[cccc::operator]]`, struct-body forms | Cut | Hooks, syntax macros (m2+) |
| `<=>` | Cut | Operator definition (m1 [step 6](PLAN-m1-step6.md)) |
| `T.f()`, `T(args)`, keyed args, `@ctor`/`@default` | Cut | Syntax macros + hooks (m2+) |
| Clang overloading (`overloadable`, `enable_if`, `diagnose_if`, `pass_object_size`) | Cut | Hooks (m2+) |
| Derive, `json.h`, `text.h` | Cut | Comptime library (m2+) |
| Checked pointers | Cut | Comptime library on passes (m2+) |
| Kernels, OpenCL, OpenMP | Cut | — |
| Statement expressions, labels as values, inline asm, case ranges, `int a[0]`, empty structs | Kept; inline asm is a no-op with a warning in the VM unless `-A/--asm-passthru` compiles it with the host cc | — |
| Nested functions | Kept | — |
| MS extensions | The few that exist are kept | — |
| Apple blocks | Kept | — |
| SIMD vectors | Cut; `vector_size` gives a layout and no operations, `ext_vector_type`, `neon_vector_type` and `neon_polyvector_type` are errors | — |
| `__builtin_*`, `__atomic_*`, `__sync_*` | Only what the kept headers and C23 need | — |
| Attributes | C23 standard, layout, and the GNU ones cccc implements (`cleanup`, `constructor`/`destructor`, `format`, `nonnull`, `returns_nonnull`, `sentinel`, `warn_unused_result`, `alloc_size`, `malloc`, `error`/`warning`, `unavailable`, `designated_init`). `alias`, `weak`, `section`, `visibility`, `used` and the advisory ones (`pure`, `const`, `cold`, `hot`, `always_inline`, `noinline`, `flatten`, `target`, `gnu_inline`) are recognized but inert, as are unknown ones | Pass-through to lowered output (m1) |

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
| VM safety (`-0`..`-3`, detectors, canaries, CFI, `--test-run`) | Cut; returns built into the core VM (m1 step 11), see [Safety](#safety) |
| VM heap (`-V`), `-T/--thread-safety`, `--trap-fp-divzero` | Kept |
| Optimiser | Kept; safety-only paths pruned |
| `-c=native`, `-m`, `-c=generated` | Kept; one portable dialect (C23 + kept GNU subset). From m1 a bare `cccc file.c` builds natively and `cccc run` runs in the VM |
| `--output-compiler`, per-compiler masks, `-E` re-spelling, `--attr-target`, `--emit-cccc` | Cut; gcc/clang layer returns as a `--plugin` library (m2+) |
| `--use-system-headers`, `--sysroot`, `-F`/`--iframework`, `-i`/`--isystem`, `--no-layout-guards`, `--no-builtin-includes`, fortify `_chk` builtins, libc bounds table | Cut |
| `-c=object`, `-O`, `-j`, `-a`, `-p`, `-d`, `-X`, `-S`, `-C`, `-e`, `-n`, `--vm-profile`, `--run`, `--ffi-*` | Kept |
| Test mode (`[[cccc::test]]`) | Built in for m0; becomes a comptime library (m1) |
| `cccc build` | Frozen scaffolding: it runs the suites, CI and benchmarks until the m1 build library replaces it |
| Debugger, REPL, watch, reload, source maps | Kept |
| Config + trust, sandbox + comptime policy, URL includes (`CCCC_HAS_CURL`), fuzzing, libbacktrace crash traces | Kept; comptime policy classes list only functions the kept runtime registers |
| `-W` warnings, `--ffi-decls`, cc drop-in flags | Kept |
| Self-hosting | After m0, once a POSIX header layer or host-header parsing exists |
| Platforms | macOS arm64, Linux arm64 and x86_64 |

## m2+: libraries

First the core moves to its own repository, which cccc then builds against. Then, rebuilt on [m1](PLAN-m1.md), roughly in order: methods and operators, derive, templates, checked pointers, overloading, the gcc/clang layer, a `dec64`/`dec128` library type, the build runner (and possibly the test runner) rewritten in guest C on a runtime process API (m1 keeps them as host natives), self-hosting, [live images](#live-images). Comptime helpers cut in m1 return here as libraries: `Serialize`/`Deserialize` and `EnumToString`/`EnumFromString` (deep pointer-aware serialization was sr.ht #1614). Then: merge `lean` into trunk, migrate the sr.ht tickets. Trunk's tracking ticket (sr.ht #2178) stays open until the merge.

### Safety

All of trunk's VM safety returns as a core VM feature in m1 [step 11](PLAN-m1.md#steps): the `-0`..`-3` levels, bounds, dangling pointers and epochs, use-after-free, uninitialised reads, overflow, canaries, CFI, type shadow and `--test-run`. It is ported from trunk, with `f31b3b21` (the m0 cut) as the reference diff. Violations report through the fault slot of the debugger hooks from step 10, so debug-on-crash stops on them. The checks run in the VM only; `-c=native` output carries none. Minimal builds can leave safety out.

### Live images

A SLIME + SBCL style workflow on a running VM, local or over a socket: an editor connects to a live program, recompiles single definitions into it, and uses the REPL, debugger restarts, inspector, cross-references (who calls, who references), macro and pass expansion, and `trace` against it. Images save and restore like `save-lisp-and-die`: the VM's heap, globals and bytecode go to a file and start again later. Builds on `--watch`/reload, the REPL, the debugger and reflection; needs a wire protocol, a side thread serving it, and a way to snapshot or refuse host pointers and FFI handles. Changing the layout of a type with live instances is rejected.

### Ideas

Not planned; notes only.

**Directives from macro expansion.** C23 6.10.5.4 stops expanded tokens from acting as a directive, so a macro reaches one through `_Pragma`: built-in `#pragma cccc include`, `define` and `undef` rows in `BUILTIN_PRAGMAS`, which makes an X-macro of headers plain C.

```c
#define STR(x) #x
#define INC(h) _Pragma(STR(cccc include h))
#define HEADERS(X) X(<stdio.h>) X("mylib.h")
HEADERS(INC)
```

- They are built-in rows because comptime pragma handlers run after preprocessing ([^pp-handlers]), too late to add macros.
- Each takes effect from the token after its `_Pragma`, the rest of the same expansion included.
- No conditionals: a generated `#if`/`#endif` could leave a conditional unbalanced across expansions.
- `_Pragma` currently drops a handler's result; `include` needs it to splice the returned tokens before the rest of the stream.
- `include` goes through `include_file`, so `#pragma once`, guards, `--watch` and the build cache track it. Under `-c=native` it should be re-emitted as an `#include` line, not inlined.
- It adds to the built-in `#pragma cccc` set the libraries are meant to shrink; a preprocess-time handler seam is the alternative.

## Open questions

| Question | Options |
|---|---|
| When to rewrite the preprocessor, parser and AST | Decided per subsystem by the size of the rewrite: small ones during m1 alongside the seams, large ones after m1 |
| Diagnostics on lowered output | `#line` mapping, or cccc's own checks |

[^pp-handlers]: The preprocessor leaves a marker for a user pragma (`mark_pragma_use`, `src/core/preprocess.c`), and the expansion pass in `src/cccc/syntax.c` runs the handler.
