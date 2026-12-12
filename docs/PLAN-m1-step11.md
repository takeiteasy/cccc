# m1 step 11: VM safety

**Status: done.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#254](https://github.com/takeiteasy/cccc/issues/254). Trunk's VM safety comes back as a core VM feature, ported from the m0 cut (`f31b3b21`) and reporting through [step 10](PLAN-m1-step10.md)'s `DBG_STOP_FAULT`.

## Done when

- `-0`..`-3`, `--safety=<list>` and `#pragma cccc config(...)` work, and every detector in [the table](#detectors) is back.
- A violation prints its report and stops in the debugger when debug-on-crash is active.
- Trunk's safety tests pass as loose tests; the trimmed suites have their safety cases back.
- `bench_compare` at `-0` shows no benchmark more than about 3% slower than the baseline taken before step 10 (step 10, commit 0); the results are in `docs/benchmarks.md`.
- The safety guides are back in `docs/`, rewritten for the new flags; `CHANGELOG.md` has the entry.
- `test`, `test_extra`, and `test` plus `test_msan` in the Linux arm64 container pass.

## Decisions

| Question | Decision |
|---|---|
| Placement | Core VM: opcodes, codegen and runtime, as trunk had them |
| Scope | All of trunk's `-0`..`-3`, including `--test-run` |
| CLI | `-0`..`-3`, plus `--safety=<list>` naming single detectors; the 21 single-detector flags and the `-B`/`-M` letters do not return, and `-P` stays a no-op |
| `#pragma cccc config(...)` | Back as a built-in pragma (a `BUILTIN_PRAGMAS` row) |
| Tests | Restored as loose tests with their flags rewritten; step 14 converts them with the rest |
| Speed | No slowdown at `-0` beyond noise |

## It is a port, not a revert

A trial `git revert f31b3b21` conflicts in 43 files. Since the cut, `ops.c` and `vm.c` have had 36 and 39 commits, and m0 later removed vectors, the wide `_BitInt` runtime, POSIX and personas, so some of the reverted code lands in files that no longer exist (`posix_statfs.c`, `obstack.c`, `host_ffi_family.h`). Each part is ported by hand from `git show f31b3b21 -- <file>`, area by area.

Code that served cut features stays out: checked-pointer derefs, vector lanes, POSIX natives (`posix_memalign` bounds, `sigaction`), the system-header layer.

## Detectors

Trunk's safety bits are 0-19 (`CCCC_VM_HEAP` at bit 17 stayed); none collides with the bits in use today (20-25), so the `CCCCFlags` values come back unchanged. `CCCC_POINTER_SANITIZER` was not a bit but `bounds | uaf | types`, so it returns as a group name, `--safety=pointers`.

| `--safety=` name | Trunk flag | Level |
|---|---|---|
| `bounds` | `CCCC_BOUNDS_CHECKS` | 2 |
| `uaf` | `CCCC_UAF_DETECTION` | 2 |
| `types` | `CCCC_TYPE_CHECKS` | 2 |
| `uninit` | `CCCC_UNINIT_DETECTION` | 2 |
| `overflow` | `CCCC_OVERFLOW_CHECKS` | 1 |
| `stack-canaries` | `CCCC_STACK_CANARIES` | 1 |
| `heap-canaries` | `CCCC_HEAP_CANARIES` | 1 |
| `leaks` | `CCCC_MEMORY_LEAK_DETECT` | 1 |
| `stack` | `CCCC_STACK_INSTR` | 3 |
| `stack-errors` | `CCCC_STACK_INSTR_ERRORS` | 3 |
| `dangling` | `CCCC_DANGLING_DETECT` | 3 |
| `alignment` | `CCCC_ALIGNMENT_CHECKS` | 3 |
| `provenance` | `CCCC_PROVENANCE_TRACK` | 3 |
| `arith` | `CCCC_INVALID_ARITH` | 3 |
| `format` | `CCCC_FORMAT_STR_CHECKS` (runtime check; compile-time stays on `-Wformat`) | 1 |
| `random-canaries` | `CCCC_RANDOM_CANARIES` | 3 |
| `poison` | `CCCC_MEMORY_POISONING` | 2 |
| `tagging` | `CCCC_MEMORY_TAGGING` | 3 |
| `cfi` | `CCCC_CFI` | 3 |

Levels follow trunk's presets: `-1` is `CCCC_SAFETY_BASIC`, `-2` `CCCC_SAFETY_STANDARD`, `-3` `CCCC_SAFETY_MAX`; each also turns on the VM heap. `--safety=` adds to the level, and `--safety=-name` removes one. Options go in `config.c` as free class. The driver API gets safety through step 12's `UnitOption`; until then a `Unit` runs at `-0`. `--test-run` is command-line only, as before.

## Fault reports

The detectors keep trunk's report text. Each one ends in `cccc_vm_note_fault(vm, kind)` and `VM_TRAP_OR_RETURN`, which step 10 routes to `stop(DBG_STOP_FAULT)` with `what` set to the detector name. Test mode's trap-versus-return check (`vm->runtime_fault`) works unchanged.

## Keeping `-0` fast

Lean is 0.67x trunk's time at the fork point, and the dispatch loop is sensitive to layout (2-4% from the handler count alone). The baseline is the one step 10 records before it starts; run `bench_compare` against it after each commit.

- Safety opcodes are emitted only when their flag is on, so `-0` bytecode is unchanged. The cost at `-0` is the larger handler table and any check left in a shared handler (`ENT3`, `LEV3`, loads and stores).
- Checks that trunk put inside shared handlers move into separate opcodes (`ENT3` against an epoch variant of it), which codegen picks at compile time.
- If the table size alone costs more than noise, the safety handlers go at the end of `OPS_X`, or into a second dispatch table that the VM switches to when any safety bit is set.

## Commits

| # | Commit | Port from `f31b3b21` |
|---|---|---|
| 1 | Flags, levels, `--safety=`, config rows, `#pragma cccc config` | `cccc.h`, `cli_options.c`, `config.c`, `main.c`, `preprocess.c` |
| 2 | Overflow, format, leaks, heap canaries, poisoning (runtime-only detectors) | `ops.c` arithmetic, `stdlib.c`, `string.c`, `heap_alloc.c` paths |
| 3 | Bounds, alignment, arith, provenance, pointer sanitizer (`CHKP3`, `CHKB`/`CHKBN`, `DYNOBJSZ`) | `codegen_addr.c`, `codegen_expr.c`, `ops.c` |
| 4 | Stack: canaries, `STKTAG`, `SCOPEIN`/`SCOPEOUT`, epochs, dangling, random canaries | `codegen_func.c`, `codegen_stmt.c`, `vm.c` frames, `ENT3`/`LEV3` variants |
| 5 | UAF, memory tagging, type shadow (`CHKT3`), uninit | `ops.c`, `heap_alloc.c`, `parse_analysis.c` |
| 6 | CFI and `--test-run` | `codegen_emit.c`, `main.c`, smoke `test_run.sh` |
| 7 | Guides, CHANGELOG, `bench_compare` and `docs/benchmarks.md` | `docs/safety*.md`, `docs/vm-opcodes-safety.md` |

Each commit restores the tests for its detectors from `f31b3b21^`: 132 deleted test files, the safety cases cut from the suites (`overflow`, `canary_variadic`, `vla`, `atomics`, `blocks`, `strings`, `per_test_flags`, `stack_safety`) and the `*_checked` suites. Tests for cut features stay out. Peephole and fusion paths that trunk gated on safety (`vm_fusion_gate.sh`) come back with the opcodes they guard.

## Open points

- Trunk's `docs/safety-threads.md` describes safety with pthreads; it is rewritten for `<threads.h>` now and revisited in step 15.
- `--safety=` names are new; the table above is the starting list and may change while the guides are written.

## Outcome

| Area | Result |
|---|---|
| Dispatch | Safety opcodes are `XS` entries sharing one `op_safety` label; extra labels in the dispatch loop cost up to 80% at `-0` |
| `-0` speed | `bench_compare` geomean 0.976 of the baseline (lua control 0.987); no benchmark above +0.9% |
| CFI | Return addresses recorded at `FRMENT` and compared at `FRMEXIT`, keyed by `bp`, instead of a `CALL`/`LEV3` shadow stack |
| `tagging` | Never reuses a freed block: raw pointers carry no generation to compare |
| `types` | One shadow byte per heap and global byte; no page sweep, no per-function FFI rules (host calls that take a pointer clear the stamps) |

Known limits, for later work:

- `stack` block-scope liveness does not fire: block locals register under the function scope.
- The linear interval scan in the dangling detector is tracked in [#263](https://github.com/takeiteasy/cccc/issues/263).
- The canary cases of the cut `test_suite_stack_safety` are not restored.
