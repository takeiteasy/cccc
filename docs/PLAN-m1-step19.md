# m1 step 19: Minimal builds

**Status: done.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#79](https://github.com/takeiteasy/cccc/issues/79). The issue listed every optional part and asked for presets; the aim is narrower: a core library an embedding host (a game, say) can link without what it never uses.

## Done when

- `make lib MINIMAL=1` and `core_lib_minimal` build a core library without the serializer, VM safety detectors, debugger engine and libbacktrace.
- `examples/embed/` links it and runs.
- A flag for a dropped feature is refused with a message, not a link error.
- `test`, `test_extra` pass.

## Decisions

| Question | Decision |
|---|---|
| Scope | One option for the library. No per-part switches, no presets, no minimal `cccc` binary; comptime, FFI and threads stay |
| Spelling | `MINIMAL=1` on `make lib`, `-DCCCC_MINIMAL=1` in the sources, `core_lib_minimal` in `build.c` |
| How parts leave | The files are left out of the source list; `src/core/minimal_stubs.c` supplies the symbols core still calls. No file is guarded by `#if` |
| Shared code | `ast_walk.c` (`serialize_ast_walk`, `NodeSet`) and `debug_lookup.c` (`cc_find_function_entry`, `cc_get_source_location`, `cc_is_valid_vm_address`) split off the serializer and `debug.c` so every build has them |
| Refusing features | `CCCC_BUILT_FLAGS` masks the flag bits: `cc_new` returns NULL for an unbuilt one, `cc_init` clears it, `#pragma cccc config` errors. The debugger tests in the dispatch loop and `WATCHPOINT_CHECK` read it, so the compiler folds them away |
| `-fasm-passthru` | Builds its thunks with the serializer, so it reports an error in a minimal library |

## Outcome

| Check | Result |
|---|---|
| `libcccc_core_min.a` against `libcccc_core.a` (`-O0`) | text 1.37 MB against 1.79 MB; archive 6.1 MB against 7.5 MB |
| `tests/smoke/core_minimal.sh` | Pass: members and symbols absent, refusals printed, a plain program runs |
| `examples/embed/` | Links the minimal library |
| Speed | Not measured: there is no minimal `cccc` binary to benchmark |
