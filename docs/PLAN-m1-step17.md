# m1 step 17: Header split

**Status: done, apart from the items under [Left for later](#left-for-later).** Part of [PLAN-m1.md](PLAN-m1.md), issue [#77](https://github.com/takeiteasy/cccc/issues/77). `src/cccc.h` is the public umbrella, `src/internal.h` is gone, and tooling state no longer sits in `VirtualMachine`/`Compiler`. Ticket-reference removal ([#262](https://github.com/takeiteasy/cccc/issues/262)) landed first, so this step is mostly moves.

## Done when

- `src/cccc.h` includes only `cccc_flags.h` and `cccc_api.h`, and `VirtualMachine` is opaque there.
- `src/internal.h` is gone; each source includes the subsystem headers it uses.
- Every header compiles alone, and nothing in `src/core` or `src/stdlib` includes a `src/cccc` header.
- Fields only `src/cccc/` uses live in `CcTooling`, not in the VM.
- `test`, `test_extra`, `test_native` and `make` pass; `tools/doclinks.c` reports no broken links.

## Decisions

| Question | Decision |
|---|---|
| Public API | `VirtualMachine` is opaque. `cc_new`/`cc_free` make and free one, `cc_compile_file`/`cc_compile_string` run preprocess, parse and codegen. `tests/host/test_embed_public.c` embeds it through `cccc.h` alone |
| Header home | Flat: core headers in `src/core/`, tooling in `src/cccc/tooling.h`, the umbrella `src/cccc.h` |
| Tooling state | A per-field rule, below |
| Where a declaration goes | Where its definition lives: a function defined in `src/cccc/` is declared in `tooling.h` |
| `internal.h` | Carved by the source file each section declares, then each file's include was rewritten from the identifiers it uses |

## Headers

| Header | Holds |
|---|---|
| `cccc.h` | Umbrella: `cccc_flags.h`, `cccc_api.h` |
| `cccc_flags.h`, `cccc_api.h` | Public: flags and warnings, the opaque VM, `Pc`, `AsmCallback`, `HostDataReloc`, the embedding calls |
| `sysdeps.h`, `common.h` | System includes; the shared preamble every internal header starts from |
| `ops.h`, `bytecode.h` | Opcodes; register file, instruction encoding, saturating conversions |
| `ast.h`, `compiler_types.h`, `vm_types.h`, `vm.h` | Tokens, types, nodes and objects; attribute, macro and hook records; FFI, heap and debugger records; `Compiler` and `VirtualMachine` |
| `lang.h`, `codegen.h`, `frontend.h` | Tokenizer, preprocessor, parser and type system; `gen`; the pipeline calls |
| `vm_runtime.h`, `debug.h`, `host.h`, `safety.h`, `exec.h` | VM runtime, debugger engine, host signals and backtraces, safety levels, host process helpers |
| `version.h` | `CCCC_RELEASE_VERSION` and `CCCC_GIT_DESC`; `tools/release.sh` reads the version here |
| `comptime_access.h` | The VM-memory containment functions `ops.c` defines |
| `src/cccc/tooling.h` | `CcTooling` and the declarations of functions defined in `src/cccc/` |

## State that left the VM

| Field class | Where |
|---|---|
| Used only by `src/cccc/`: preparse seeds, session state, `syntax_try`, `macro_prog`, `macro_vararg_nodes`/`strs`/`string_mode`, `comptime_pending`, reload and emit-recording flags, passes, URL flags, `macro_gensym_counter`, `comptime_allow` | `CcTooling`, held as `vm->tooling` and made by the registry hooks |
| Debugger UI: compiled breakpoint conditions (`DbgCond`, `conds`) and the frame variable | `CcTooling` |
| Shared with core: macro mode, comptime tables, test mode (`test_fns`, `testing_mode`, ...), the include graph for `--watch`, `pending_*` frame-operation values | Stay: core reads them |

## Left for later

| Item | Why |
|---|---|
| Group the shared fields into named sub-structs ([#298](https://github.com/takeiteasy/cccc/issues/298)) | Cosmetic and it moves hot fields; `bench_compare` has not been run since the moves |
| Core still embeds and injects `reflection.h`, `testing.h` and `building.h` ([#299](https://github.com/takeiteasy/cccc/issues/299)) | `std_table.c` holds their bytes and `preprocess.c` injects them; removing the edge needs injection hooks, which belong with the embeddable core ([#78](https://github.com/takeiteasy/cccc/issues/78)) |
| `error()` exits the process ([#300](https://github.com/takeiteasy/cccc/issues/300)) | An embedder that hits a plain `error()` loses its host; #78 decides how embedding handles fatal errors |

## Outcome

| Check | Result |
|---|---|
| `test` | Pass, 3,070 tests |
| `test_extra`, `test_native`, `make` (macOS) | Pass |
| `tests/smoke/header_selfcontained.sh`, `core_seam.sh` | Pass |
| Linux, `bench_compare` | Not run |
