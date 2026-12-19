# m1 step 18: Embeddable core

**Status: done.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#78](https://github.com/takeiteasy/cccc/issues/78). Step 17 left nothing in `src/core` or `src/stdlib` that names `src/cccc`; this step builds that as a library and shows a host using it.

## Done when

- The core builds as its own static library, without `src/cccc` on its include path.
- A host program calls compiled code through `cccc.h` alone, and `tests/smoke/embed_example.sh` runs it.
- `test`, `test_extra` and `test_native_loose` pass.

## Decisions

| Question | Decision |
|---|---|
| Library | `core_lib` (`build.c`) and `make lib` build `src/core` + `src/stdlib`; the std and shim tables stay in `libembedded.a` |
| Include direction | The library is compiled without `-Isrc/cccc`, so a core include of a cccc header fails the build. `header_selfcontained.sh` no longer greps for it; `core_seam.sh` still checks symbols |
| Who links it | `cccc` itself (`make`, and the `build.c` exe targets that make `cccc`, `cccc-release` and the opt-test binaries). The sanitizer binaries link their own instrumented copy (`cccc_core_asan`, `_tsan`, `_ubsan`, `_msan`). AFL, profiling, fuzz, `libcccc` and host-test targets compile core directly |
| Calling guest code | `cc_call(vm, name, CcArgs *, &ret, &fret)`: integer, floating and stack arguments, the first call runs constructors; destructors and `atexit` run only in `cc_run`. `CcArgs` is the old `CcGuestArgs` |

## Serializer edges

The serializer stays in core. `serialize_*.c` reaches `dump.c` and `json.c`, both core. `serialize_ast_walk` is shared with `src/cccc/debugger.c`, `reflection.c` and `wrapper_confine.c`, which depend on core in the allowed direction. A minimal build ([#79](https://github.com/takeiteasy/cccc/issues/79)) that drops the serializer has to keep that walk.

## Outcome

| Check | Result |
|---|---|
| `test` (macOS), Linux aarch64 `test` | Pass |
| `examples/embed/` | Runs in `test_smoke` (`embed_example.sh`) |
| `test_msan` (Linux amd64 container) | Pass |
| A core file including `tooling.h` | Fails to build `core_lib` |
