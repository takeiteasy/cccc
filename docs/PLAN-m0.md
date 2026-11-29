# m0: cut down

**Status: planned.** Part of [PLAN.md](PLAN.md). m0 deletes; it adds only `__cccc_reflect`, the understood-and-lowered refusals and the `src/core/`/`src/cccc/` split.

Rule for every step: delete the feature, its docs and its tests together, keep `test` green, and sort the touched files into `src/core/` or `src/cccc/`.

## Done when

- Every row of the [cut map](#cut-map) is removed.
- `./cccc --build build.c --build-target=test` passes (suites, VM and `-c=native`) on macOS arm64, Linux arm64 and Linux x86_64.
- `test_msan`, `test_asan` and `test_ubsan` pass in the Linux container.
- Loose tests for cut features are deleted; the remaining core loose tests pass.
- `bench_compare` re-run and `docs/benchmarks.md` updated, with slowdowns reported.
- `docs/`, `README.imd`/`README.md`, `CHANGELOG.md` and the fork's `CLAUDE.md` describe only what remains.
- The m1 page is written.

`test_leaks` and the self-hosting gate are not part of m0.

## Setup

| Step | Detail |
|---|---|
| Worktree | `git worktree add -b lean ../cccc-lean trunk`, so `CLAUDE.md`, `README.imd` and the generated `src/std.c` stay per-tree; `git submodule update --init` before the first build |
| Directories | Create `src/core/` and `src/cccc/`; widen the source globs in the `Makefile` (`SRCS`) and `build.c` (`AddSourcesGlob`, `ouroboros_link_objects`) to cover them, so files can move at any step |
| Baseline | `test` passes on the untouched branch before the first cut |
| CI | `.builds/linux-amd64.yml`'s guard also accepts `refs/heads/lean` |
| Tracking | One GitHub epic issue for m0, one issue per step below |
| `CLAUDE.md` | Trimmed copy for the fork: drop the rules for removed subsystems (attribute/builtin masks, host FFI family, canonical numbering, shims that go) as their steps land |

## Cut map

Counts of loose tests are rough (`grep` over `tests/test_*.c` and `tests/macros/test_*.c`, 3,013 files) and overlap between rows.

| Feature | Source | Headers | Docs | Suites | Loose |
|---|---|---|---|---|---|
| Kernels, OpenCL, OpenMP | `parse_kernel.c`, `parse_opencl.c`, `parse_omp.c`, `stdlib/kernel.c`, shims `kernel/`, `omp/`, `pool/` | `cccc/kernel.h`, `cccc/opencl.h`, `omp.h` | `kernels.md`, `opencl.md`, `openmp.md`, `attributes-kernel.md` | `kernel*`, `opencl*`, `openmp*` | ~147 |
| Derive | — | `cccc/derive.h`, `cccc/json.h`, `cccc/text.h` | `derive*.md` | `derive_*`, `json_*` | — |
| Methods, operators, sugar, `<=>` | method/operator paths in `parse_postfix.c`, `parse_expr.c`, `parse_decl.c` | — | `methods.md`, `operators.md`, `syntax.md`, `cpp.md` | `methods*`, `operator*`, `operators_struct`, `ctor_call*`, `param_defaults` | ~38 |
| Overloading | `overload.c`, `fn_cond.c` | — | `attributes-overloadable*.md` | `overloadable*`, `enable_if*`, `pass_object_size`, `compat_family*` | ~48 |
| Templates | `parse_template.c` | — | `templates*.md`, `macros-templates.md` | `template*` | ~105 |
| Checked pointers | `parse_checked.c`, `checked_libc.c`, shims `checked/` | — | `safety-checked-*.md`, `checked-interfaces-impl.md`, `safety-bounds.md`, `attributes-bounds.md` | `checked_*` | ~196 |
| VM safety | safety opcodes in `ops.c`/`vm.c`, CHKP/canary/epoch paths in `codegen_*.c` and the peephole pass | — | `safety*.md`, `vm-opcodes-safety.md`, `debugger-crash.md` (narrowed) | `*_checked`, `canary_variadic`, `stack_safety`, `overflow` (review) | ~63 by flags |
| SIMD vectors | vector paths in parser, codegen, VM (`VReg`) | — | `attributes-kernel.md#vector-size` | `ext_vector*`, `vector_*` | ~71 |
| Apple blocks | `parse_blocks.c` | — | coverage rows | `blocks`, `overloadable_block*` | ~50 |
| Decimal (VM side) | `stdlib/decimal.c`, `stdlib/decimal_math.c`, BID build hooks | `decimal_math.h` | `vm-decimal.md` | `decimal` (rewritten as lowering-only) | ~7 |
| Wide `_BitInt` runtime | `stdlib/wide_bitint*` VM side, the `wide_bitint` shim | — | `native-differences.md` rows | review | — |
| Old spellings | `@name` rewrite, `^^`, backticks in `tokenize.c`/`preprocess.c`/`macros.c` | — | `syntax.md`, `macros-quoting.md`, `attributes-syntax.md` | converted | ~242 `@`, ~479 backtick (review) |
| Directive routes | route detection in `preprocess.c`, `route` column of `attr_registry.c`, per-body macro isolation, `--allow-comptime-pp-bleed`, `--comptime-include-all`, `--emit-only` | — | `macros-includes.md`, route sections of `attributes-cccc.md`, `macros-emit.md`, `macros-execution.md#macro-isolation` | converted | ~68 files |
| Compiler personas | `--output-compiler`, masks in `attr_registry.c`/`builtin_registry.c`, `-E` re-spelling, `--compiler-family` | — | `output-compiler.md`, `headers-sdk.md`, `headers-native.md` (system-header parts) | `attr_spellings` (review), `predefined_macros` (review) | ~42 |
| System headers | `--use-system-headers`, `--sysroot`, `host_shadow_macros.h`, POSIX parts of `host_values.c` | — | `headers-sdk.md` | `frameworks`, `chk_glibc_entry_points` | — |
| Fortify | `stdlib/fortify.c`, `_chk` builtin tables in `parse_decl.c` | — | `attributes-*` rows | `builtin_chk*`, `libc_fortify_extras`, `wide_fortify_extras` | ~2 |
| POSIX runtime | `stdlib/posix*.c`, `obstack.c`, guest pthread API in `pthread.c`, `host_ffi_family.h`, shims `posix_compat/`, `reallocarray/`, most of `canonical_const/` | `sys/`, `arpa/`, `net/`, `netinet/`, `unistd.h`, `pthread.h`, `poll.h`, `termios.h`, … | POSIX rows in `stdlib.md`, `threading.md` (rewritten for C11) | `posix`, `threads` (rewritten for `<threads.h>`) | ~110 |
| Comptime builtins for cut features | `reflection.c`, `macros.c`, `comptime_args.c`, `comptime_policy.c` rows | `cccc/reflection.h` | `macros-*.md`, `comptime-builtins.md` | — | — |

Every removal also deletes its rows in `std_table.c`, `shims.h`, `config.c`, `builtin_registry.c`, `attr_registry.c` and `comptime_policy.c`, and its host tests (`tests/host/`): `test_derive_attr_list` goes with derive, `test_host_ffi_family` with the POSIX runtime; `test_builtin_list` and `test_config` shrink.

Kept files that touch cut features (`parse_types.c`, `parse_postfix.c`, `type.c`, `serialize_*.c`, `codegen_*.c`) lose those paths in the row's step.

### What stays

| Kept | Notes |
|---|---|
| Shims `threads/`, `uchar/` | C11 threads and `<uchar.h>` on hosts that lack them |
| Shim `dlfcn/`, `include/dlfcn.h` | Guest `dlopen` stays as the one POSIX exception |
| Shim `native_accessor/` | Minus the `optarg`/`environ` accessors |
| Shim `canonical_const/` locale files | `setlocale.c`; the POSIX files (`sysconf`, `pathconf`, `confstr`, `sched_*`, `nl_langinfo*`, `newlocale`) go |
| `c23_math`, `c23_mem`, `c23_strtol` runtimes | Standard C23 functions host libcs lack |
| `build.c` and `include/cccc/building.h` | Frozen; `build.c` uses only `<stdio.h>` and `<string.h>`, so it survives the POSIX and header cuts |

## Steps

Leaves first, so each step deletes code nothing else still needs.

| # | Step | Notes |
|---|---|---|
| 1 | Kernels, OpenCL, OpenMP | Self-contained. Inline asm: the VM refuses it from here on, so convert the kept `asm*` suites to `-c=native` or compile-only |
| 2 | Derive | Uses methods; goes before them |
| 3 | Methods, operators, sugar, `<=>` | Binding table and `RegisterMethod` go |
| 4 | Overloading | Itanium mangling and Clang ranking go |
| 5 | Templates | |
| 6 | Checked pointers | Before safety: checked derefs emit safety opcodes |
| 7 | VM safety | Opcodes, levels and detectors; prune optimiser paths that only served them. Debug-on-crash now fires only on VM-detected faults that remain (traps, aborts, signals) |
| 8 | SIMD vectors, Apple blocks | `vector_size` and `ext_vector_type` become errors; drop the vector arm of `va_arg` in `include/stdarg.h` |
| 9 | Numerics | Delete BID and the VM's wide runtime; add the VM refusals; folding capped at 128 bits |
| 10 | Spellings and directive routes | Add `__cccc_reflect(name)` and `#pragma cccc shared begin`/`end`; make file-scope macros visible to comptime bodies; convert kept tests, examples and `include/cccc/*.h` (routes to pragma blocks and mode macros); then delete `@name`, `^^`, backticks and directive routes |
| 11 | Personas, system headers, fortify | Builtin and attribute rows lose their gcc/clang masks; `__has_*` answers what cccc supports |
| 12 | POSIX runtime | Guest `<threads.h>` stays on the VM's pthread-based implementation |
| 13 | Header prune | Keep the C23 set: `assert` `complex` `ctype` `errno` `fenv` `float` `inttypes` `iso646` `limits` `locale` `math` `setjmp` `signal` `stdalign` `stdarg` `stdatomic` `stdbit` `stdbool` `stdckdint` `stddef` `stdint` `stdio` `stdlib` `stdnoreturn` `string` `tgmath` `threads` `time` `uchar` `wchar` `wctype`, plus `dlfcn.h` and `include/cccc/` |
| 14 | Comptime API prune | Remove builtins whose feature is gone; keep `reflection.h` in step |
| 15 | Core/cccc sort | Finish moving files; list what crosses the line as m1's seam inventory |
| 16 | Close out | Docs, README, CHANGELOG, `CLAUDE.md`, benchmarks, acceptance runs, write the m1 page |

## Policies m0 introduces

- **Understood and lowered.** A construct the VM does not run (`_Decimal*`, `_BitInt` over 128, inline asm) gets a compile error naming `-c=native` when the VM would have to execute it.
- **Model it or reject it.** An attribute that changes a type or layout and is not modelled is an error, never silently ignored: `vector_size`, `ext_vector_type`, `mode`, `transparent_union`, `may_alias` (sr.ht #2177).
- **Constant folding** stops at 128-bit integers; decimal and wider constants are lowered as written.
