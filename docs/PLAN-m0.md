# m0: cut down

**Status: done.** Part of [PLAN.md](PLAN.md); [PLAN-m1.md](PLAN-m1.md) is next. m0 deletes; it adds only `__cccc_reflect`, the understood-and-lowered refusals and the `src/core/`/`src/cccc/` split.

Rule for every step: delete the feature, its docs and its tests together, keep `test` green, and move each touched file that clearly belongs to one side into `src/core/` or `src/cccc/`; files that mix both wait for step 15.

## Done when

- Every row of the [cut map](#cut-map) is removed.
- `./cccc --build build.c --build-target=test` passes (suites, VM and `-c=native`) on macOS arm64, Linux arm64 and Linux x86_64.
- `test_msan`, `test_asan` and `test_ubsan` pass in the Linux container.
- Loose tests and smoke scripts for cut features are deleted; `test_extra` passes.
- `bench_compare` re-run and `docs/benchmarks.md` updated, with slowdowns reported.
- `docs/`, `README.imd`/`README.md`, `CHANGELOG.md` and the fork's `CLAUDE.md` describe only what remains.
- [PLAN-m1.md](PLAN-m1.md) has the seam inventory and every gap deferred during m0.

`test_leaks` and the self-hosting gate are not part of m0.

## Setup

| Step | Detail |
|---|---|
| Worktree | `git worktree add -b lean ../cccc-lean trunk`, so `CLAUDE.md` and `README.imd` stay per-tree; copy the untracked `README.imd` from trunk's tree; `git submodule update --init` (`vendor/libbacktrace`) before the first build |
| Directories | Create `src/core/` and `src/cccc/`; widen the source globs in the `Makefile` (`SRCS`, header dependencies), `build.c` (`add_cccc_sources`, `ouroboros_exe`, `ouroboros_single`), `tools/bench.py` and `tests/host/test_builtin_list.c` to cover them, so files can move at any step |
| Include roots | `-Isrc -Isrc/core -Isrc/cccc` in the `Makefile`, `build.c` (`add_cccc_flags`) and `compile_flags.txt`; a moved file's includes become bare (`"internal.h"`). Exact paths (`ops.c`, `main.c`, `std_table.c`, `shim_table.c`, `tools/testcheck.c`, `tools/release.sh`) follow their files; `ops.c` moves with `vm.c`, which includes it |
| Baseline | `test` and `test_extra` pass on the untouched branch before the first cut |
| CI | Done: `.builds/linux-amd64.yml`'s guard accepts `refs/heads/lean` |
| Tracking | One GitHub epic issue for m0, one issue per step below |
| `CLAUDE.md` | Trimmed copy for the fork: drop the rules for removed subsystems (attribute/builtin masks, host FFI family, canonical numbering, shims that go) as their steps land |

## Cut map

Counts of loose tests are rough (`grep` over `tests/test_*.c` and `tests/macros/test_*.c`, 3,013 files) and overlap between rows.

| Feature | Source | Headers | Docs | Suites | Loose |
|---|---|---|---|---|---|
| Kernels, OpenCL, OpenMP | `parse_kernel.c`, `parse_opencl.c`, `parse_omp.c`, `stdlib/kernel.c`, shims `kernel/`, `omp/`, `pool/`, `-f openmp`, `-x cl`, `test_parallel` area, `Doxyfile` rows | `cccc/kernel.h`, `cccc/opencl.h`, `omp.h` | `kernels.md`, `opencl.md`, `openmp.md`, `attributes-kernel.md` | `kernel*`, `opencl*`, `openmp*` | ~147 |
| Derive | `examples/readme/derive.c` and its `README.imd` block | `cccc/derive.h`, `cccc/json.h`, `cccc/text.h` | `derive*.md` | `derive_*`, `json_*` | — |
| Methods, operators, sugar, `<=>` | method/operator paths in `parse_postfix.c`, `parse_expr.c`, `parse_decl.c` | — | `methods.md`, `operators.md`, `syntax.md`, `cpp.md` | `methods*`, `operator*`, `operators_struct`, `ctor_call*`, `param_defaults` | ~38 |
| Overloading | `overload.c`, `fn_cond.c` | — | `attributes-overloadable*.md` | `overloadable*`, `enable_if*`, `pass_object_size` | ~48 |
| Templates | `parse_template.c`, `same_template_origin` in `linker.c`; smoke `generated_template_instances`, `template_instance_weak`, `template_preprocess_roundtrip`, `instantiate_two_inputs`, `emit_block_template_roundtrip` | — | `templates*.md`, `macros-templates.md` | `template*` | ~105 |
| Checked pointers | `parse_checked.c`, `checked_libc.c`, shims `checked/`, the `assume` bounds cast | — | `safety-checked-*.md`, `checked-interfaces-impl.md`, `attributes-bounds.md` | `checked_*` | ~196 |
| VM safety | safety opcodes in `ops.c`/`vm.c`, CHKP/canary/epoch paths in `codegen_*.c` and the peephole pass, `--test-run`, `test_safety` area | — | `safety*.md` (after `safety-vm-heap.md`, `safety-threads.md` and `safety-ffi.md` move to kept names), `vm-opcodes-safety.md`, `debugger-crash.md` (narrowed), `attributes-format.md` (runtime check part) | `*_checked`, `canary_variadic`, `stack_safety`, `overflow` (review) | ~63 by flags |
| SIMD vectors | vector paths in parser, codegen, VM (`VReg`); `neon_vector_type`, `neon_polyvector_type` | — | `attributes-vectors.md` | `ext_vector*`, `vector_*` | ~71 |
| Apple blocks | `parse_blocks.c`, `__block` | — | coverage rows | `blocks`, `overloadable_block*` | ~50 |
| Decimal (VM side) | `stdlib/decimal.c`, `stdlib/decimal_math.c`, BID build hooks (`CCCC_HAS_DECIMAL`, `tools/fetch_intel_bid.sh`, `tools/intel_bid.sha3-256`, its `THIRD_PARTY_NOTICES.md` entry) | `decimal_math.h` (and its include in `math.h`) | `vm-decimal.md` | `decimal` (rewritten as lowering-only) | ~7 |
| Wide `_BitInt` runtime | `stdlib/wide_bitint*` VM side, the `wide_bitint` shim | — | `native-differences.md` rows | review | — |
| Old spellings | `@name` rewrite, `^^`, backticks in `tokenize.c`/`preprocess.c`/`macros.c` | — | `syntax.md`, `macros-quoting.md`, `attributes-syntax.md` | converted | ~242 `@`, ~479 backtick (review) |
| Directive routes | `examples/ccccl/` (deleted, returns as an m1 reader test), route detection in `preprocess.c`, `route` column of `attr_registry.c`, per-body macro isolation, `--allow-comptime-pp-bleed`, `--comptime-include-all`, `--emit-only` | — | `macros-includes.md`, route sections of `attributes-cccc.md`, `macros-emit.md`, `macros-execution.md#macro-isolation` | converted | ~68 files |
| Compiler personas | `--output-compiler`, masks in `attr_registry.c`/`builtin_registry.c`, clang report-only attribute rows, the persona-driven part of the `-E` re-spelling (the default re-spelling stays), `--attr-target`, `--emit-cccc`, `--compiler-family`; smoke `output_compiler`, `compiler_family_auto`, `attr_output_home_ns`, `emit_cccc` | — | `output-compiler.md`, `headers-sdk.md`, `headers-native.md` (system-header parts) | `compat_family*`, `attr_spellings` (review), `predefined_macros` (review) | ~42 |
| System headers | `--use-system-headers`, `--sysroot`, `-F`/`--iframework`, `-i`/`--isystem`, `--no-layout-guards`, `--no-builtin-includes`, `host_shadow_macros.h`, `host_values.c`, `host_ffi_family.h` and the `__cccc_host_*` passthroughs, the ouroboros and `bench_memory` build targets, the `building.h` system-header calls, `bench.py --selfhost`; host test `test_sdk_headers`; smoke `system_headers_canonical`, `os_log_sysroot`, `host_headers_vm`, `layout_guards_*` | `Availability.h` | `headers-sdk.md` | `frameworks`, `chk_glibc_entry_points` | — |
| Fortify | `stdlib/fortify.c`, `_chk` builtin tables in `parse_decl.c`; smoke `fortified_headers` | — | `attributes-*` rows | `builtin_chk*`, `libc_fortify_extras`, `wide_fortify_extras` | ~2 |
| POSIX runtime | `stdlib/posix*.c` (dlfcn registration split out first), `obstack.c`, guest pthread API in `pthread.c` (the C11 threads layer stays), `CCCC_HAS_NDBM`, shims `posix_compat/`, `reallocarray/`, most of `canonical_const/`, POSIX names in the comptime policy classes| `sys/`, `arpa/`, `net/`, `netinet/`, `unistd.h`, `pthread.h`, `poll.h`, `termios.h`, `getopt.h`, `xlocale.h`, `iconv.h`, … | POSIX rows in `stdlib.md`, `threading.md` (rewritten for C11) | `posix`, `threads` (rewritten for `<threads.h>`) | ~110 |
| Comptime builtins for cut features | `reflection.c`, `macros.c`, `comptime_args.c`, `comptime_policy.c` rows | `cccc/reflection.h` | `macros-*.md`, `comptime-builtins.md` | — | — |

Every removal also deletes its smoke scripts (`tests/smoke/`), loose area targets, and rows in `std_table.c`, `shims.h`, `config.c`, `builtin_registry.c`, `attr_registry.c` and `comptime_policy.c`, and its host tests (`tests/host/`): `test_derive_attr_list` goes with derive, `test_host_ffi_family` with the system headers; `test_builtin_list` and `test_config` shrink.

Kept files that touch cut features (`parse_types.c`, `parse_postfix.c`, `type.c`, `serialize_*.c`, `codegen_*.c`) lose those paths in the row's step.

### What stays

| Kept | Notes |
|---|---|
| Shims `threads/`, `uchar/` | C11 threads and `<uchar.h>` on hosts that lack them |
| Shim `dlfcn/`, `include/dlfcn.h` | Guest `dlopen` stays as the one POSIX exception |
| Shim `native_accessor/` | Minus the `optarg`/`optind`/`opterr`/`optopt`/`optreset`/`environ` accessors |
| Shim `canonical_const/` locale files | `setlocale.c`; the POSIX files (`sysconf`, `pathconf`, `fpathconf`, `pc_map`, `confstr`, `sched_*`, `nl_langinfo*`, `nl_item_xlate`, `newlocale`) go |
| `c23_math`, `c23_mem`, `c23_strtol` runtimes | Standard C23 functions host libcs lack |
| VM heap (`-V`), `-T/--thread-safety`, `--trap-fp-divzero` | Survive the VM safety cut |
| GNU attributes cccc implements | `cleanup`, `constructor`/`destructor`, `format`, `nonnull` (and its flow checker), `returns_nonnull`, `sentinel`, `warn_unused_result`, `alloc_size`, `malloc`, `error`/`warning`, `unavailable`, `designated_init`; `[[cccc::optimize]]` |
| `-c=object`, debug and driver flags | `-O`, `-j`, `-a`, `-p`, `-d`, `-X`, `-S`, `-C`, `-e`, `-n`, `--vm-profile`, `--run`, `--ffi-*` |
| `CCCC_HAS_CURL`, libbacktrace | URL includes and crash traces |
| `build.c` and `include/cccc/building.h` | Frozen, minus the system-header calls (`UseSystemHeaders`, `AddSystemInclude`, `AddFrameworkPath`); `build.c` uses only `<stdio.h>`, `<stdlib.h>` and `<string.h>`, so it survives the POSIX and header cuts |

## Steps

Leaves first, so each step deletes code nothing else still needs.

| # | Step | Notes |
|---|---|---|
| 1 | Kernels, OpenCL, OpenMP | Self-contained. `cccc_visible_lanes` goes too (it only affected OpenCL input); the vector sections of `attributes-kernel.md` move to `attributes-vectors.md` until step 8 |
| 2 | Derive | Uses methods; goes before them |
| 3 | Methods, operators, sugar, `<=>` | Binding table and `RegisterMethod` go |
| 4 | Overloading | Itanium mangling and Clang ranking go |
| 5 | Templates | |
| 6 | Checked pointers | Before safety: checked derefs emit safety opcodes |
| 7 | VM safety | Opcodes, levels, detectors and `--test-run`; prune optimiser paths that only served them. Rename the kept `safety-*.md` pages before deleting the rest. Trim safety flags out of `per_test_flags`, `vla`, `strings`, `atomics`, `attributes`, `misc`. The `format` attribute's `-W` checks stay; `--format-string-checks` goes. Debug-on-crash now fires only on VM-detected faults that remain (traps, aborts, signals) |
| 8 | SIMD vectors, Apple blocks | `vector_size`, `ext_vector_type` and `neon_*` become errors; drop the vector arm of `va_arg` in `include/stdarg.h`. Trim `complex_calls`, `arrays`, `operand_types`, `vm_peephole_args` |
| 9 | Numerics | Delete BID and the VM's wide runtime; add the VM refusals; folding capped at 128 bits. Trim `c23`, `logical_branch`, `structs` to lowering and refusal tests |
| 10 | Spellings and directive routes | Add `__cccc_reflect(name)` and `#pragma cccc shared begin`/`end`; make file-scope macros visible to comptime bodies; convert kept tests (`member_attrs`, `param_attrs`, `const_int_value`, `attributes`, `varargs`, `bytecode`, `testing_framework`), examples (`examples/readme/comptime.c` minus its template part), `build-recipes.md` and `include/cccc/*.h` (routes to pragma blocks and mode macros); delete `examples/ccccl/`; then delete `@name`, `^^`, backticks and directive routes |
| 11 | Personas, system headers, fortify | Builtin and attribute rows lose their gcc/clang masks; `__has_*` answers what cccc supports; `test_doc_attr_namespaces` shrinks; fix or drop `bench_memory` (`bench.py --selfhost` uses `--use-system-headers`) |
| 12 | POSIX runtime | First inline what kept headers take from POSIX ones (`threads.h` includes `<pthread.h>`; `stdio.h` and `time.h` include `sys/types.h`) and split `posix.c` (dlfcn stays) and `pthread.c` (C11 threads stay). Guest `<threads.h>` stays on the VM's pthread-based implementation. Prune the comptime policy classes; trim `output_capture`. The POSIX headers go in this step, with the non-C23 declarations of the kept headers (`popen`, `getline`, `setenv`, `strtok_r`, `clock_gettime`, `sigaction`, `newlocale`, the `_l` functions, `sigsetjmp`, `posix_memalign`, `reallocarray`) |
| 13 | Header prune | Deletes what step 12 left: any header outside the C23 set and its `std_table.c` row. Keep the C23 set: `assert` `complex` `ctype` `errno` `fenv` `float` `inttypes` `iso646` `limits` `locale` `math` `setjmp` `signal` `stdalign` `stdarg` `stdatomic` `stdbit` `stdbool` `stdckdint` `stddef` `stdint` `stdio` `stdlib` `stdnoreturn` `string` `tgmath` `threads` `time` `uchar` `wchar` `wctype`, plus `dlfcn.h` and `include/cccc/` |
| 14 | Comptime API prune | Remove only builtins whose feature is gone (methods, templates, build targets, derive helpers, `quote_lazy`); generators, `macroexpand`, `Dump*`, comptime variables, call-site macros, token builtins and attribute handlers wait for the m1 redesign. Keep `reflection.h` and `test_reflection_node_kinds` in step |
| 15 | Core/cccc sort | Finish moving files; list what crosses the line in [PLAN-m1.md](PLAN-m1.md#seam-inventory) |
| 16 | Close out | Docs, README (regenerated from `README.imd` with a curl-enabled `./cccc`), CHANGELOG, `CLAUDE.md`, benchmarks, acceptance runs |

## Verifying a step

| When | Run |
|---|---|
| Every step | `test`, the loose area targets the step touched, `test_smoke` when smoke scripts change, `tools/doclinks.c` |
| Steps 7, 9, 12, 13 | Also `test` in the Linux container |
| Step 16 | The [Done when](#done-when) list |

A gap found while cutting goes in [PLAN-m1.md](PLAN-m1.md#deferred-from-m0); an unrelated bug gets a GitHub issue.

## Policies m0 introduces

- **Understood and lowered.** A construct the VM does not run (`_Decimal*`, `_BitInt` over 128) gets a compile error naming `-c=native` when the VM would have to execute it.
- **Model it or reject it.** An attribute that changes a type or layout and is not modelled is an error, never silently ignored: `vector_size`, `ext_vector_type`, `mode`, `transparent_union`, `may_alias` (sr.ht #2177).
- **Constant folding** stops at 128-bit integers; decimal and wider constants are lowered as written.

## Carried cleanups

Found while cutting; each is settled by the step named, or at close-out.

| Item | Settled by |
|---|---|
| `cc_overload_pick` and other helpers left non-static or unused | Done: 18 unreferenced functions deleted, two made static |
| Trunk's OpenCL test failure has no sr.ht ticket | Open: needs the failure's details from the user |
