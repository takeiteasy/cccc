# Architecture

Contributor notes: where the code is, and which part may use which.

cccc is a C23 compiler core with a comptime layer on top. The core does not know the
layer: it builds and links without it.

| Folder | Holds |
|---|---|
| `src/core/` | Preprocessor, parser, VM, code generator, lowering to C, host process helpers |
| `src/stdlib/` | The VM's C runtime. Counts as core |
| `src/cccc/` | Comptime, test mode, debugger, REPL, watch, config, sandbox, URL includes, build runner |
| `src/shims/` | C text that native builds emit |
| `include/` | The bundled C headers |
| `include/cccc/` | The comptime API and the libraries written on it |
| `vendor/` | Third-party code |
| `tests/`, `tools/`, `examples/` | See [test-infrastructure.md](test-infrastructure.md) |

`src/core/cccc.h` is the public [embedding API](embedding.md). The declarations of a
subsystem are in a header beside its sources (`lang.h`, `vm_runtime.h`, `bytecode.h`,
`src/cccc/tooling.h`). Includes are bare (`"lang.h"`): the include roots are `src/core`,
`src/cccc` and `vendor`. The design record is [PLAN.md](PLAN.md).

## Core and layer

The core reaches the layer through tables of functions only:

| Hook | For |
|---|---|
| `src/core/parse_site.c`, `ComptimeVmHooks` | The comptime engine |
| `VmDebugHooks` | The debugger's interface and `--watch`. `src/core/debug.c` is the engine |

`src/core` and `src/stdlib` build as the static library `cccc_core` without
`-Isrc/cccc`, so including a header of the layer is a compile error.
`tests/smoke/core_seam.sh` fails when a core object needs a symbol the layer defines.

The comptime engine is a library of its own for embedding hosts. It uses nothing else of
the layer: the command hands it what it needs from there in `cccc_comptime_tool`
(`src/cccc/comptime_tool.c`), and turns the engine on with a constructor. A host calls
`cc_enable_comptime`, for which the core has a weak stand-in (`src/core/no_comptime.c`).

| Build | Gives |
|---|---|
| `make lib`, `core_lib` in `build.c` | The core library |
| `make comptime`, `comptime_lib` | The comptime engine, to link beside it |
| `make lib MINIMAL=1`, `core_lib_minimal` | The same for embedding, without native output, the safety heap, the debugger and libbacktrace. `minimal_stubs.c` stands in, and `CCCC_BUILT_FLAGS` masks the flags it lacks |

## Two builds

`make` builds `./cccc` in one pass and is the main build. `build.c` is the same build
through [`cccc build`](build.md), with the test, sanitizer and benchmark targets, and
leaves `./cccc` alone.

Both find the sources by folder: `SRC_DIRS` and `CORE_SRCS` in the `Makefile`,
`cccc_source_globs` in `build.c`. Some files are named by path, so moving one means
editing both: `ops.c` (which stays beside `vm.c`), `main.c`, `std_table.c`,
`shim_table.c`, `tools/testcheck.py` and `tools/release.sh`. `build.c` includes only
`<stdio.h>`, `<stdlib.h>`, `<string.h>` and `<cccc/building.h>`.

## Syntax tree

`Type`, `Node`, `Obj` and `Token` keep what is used often in the struct itself, and the
rest in groups that are allocated when needed (`TypeAttrs`, `NodeChk`, `ObjFn`,
`TokenLit` and others). A `_Static_assert` beside each struct caps its size.

| To | Use |
|---|---|
| Read | `type_attrs(t)->f`, `node_chk(n)->f`, `obj_fn(o)->f`, `tok_lit(t)->f`. Without a group, all fields are zero |
| Write | The `*_mut(vm, x)` functions, and only when there is a value, as they allocate |
| Copy | `type_assign`, `node_clone`, `node_assign`, `obj_assign`, `token_assign`. `*a = *b` shares the groups, so it is only right when `b` is discarded |

Never write to a shared type such as `ty_int`. `TokenState` is immutable and shared by a
run of tokens (`cc_stamp_token_state`).

## Shims for native builds

A native build adds small C functions for what the host lacks. Each is one file,
`src/shims/<group>/<name>.c`. It is text, comments included: `src/core/shim_table.c` embeds
it and `src/core/serialize_shims.c` decides when to emit it. The functions are `static`,
so that separately compiled objects link together
(`tests/smoke/native_objects_link.sh`).

Some runtimes are compiled into the VM as well, so that both agree by construction:

| Folder in `src/stdlib/` | Holds | Included by |
|---|---|---|
| `c23_math` | C23 `<math.h>` functions host libraries lack. Uses `__builtin_*` only, never `<math.h>` | `math.c` |
| `c23_mem` | `memset_explicit`, `memalignment`, `free_sized`. Includes no header | `stdlib.c` |
| `c23_strtol` | The `0b` prefix of `strtol` and its relatives | `stdlib.c` |
| `overflow` | The overflow builtins | `ops.c` |
| `wide_bitint` | `_BitInt` above 128 bits. Shim text only: the VM refuses that width | nothing |

They stay in folders of their own, as every `.c` directly in `src/stdlib/` is compiled.
[native-impl.md](native-impl.md) has more on the output.

## Vendored code

| Code | State |
|---|---|
| `libffi/` | Unmodified and pruned. Update with `tools/update_libffi.sh <tag>`, then compare the handwritten `src/ffi/fficonfig.h` with upstream's `./configure` on each platform |
| `libbacktrace/` | Git submodule |
| `tomlc17` | Unmodified. `src/cccc/toml.c` wraps it |
| `dmon.h` | Four patches: an `EINTR`-safe `select`, a lock around the FSEvents list, events for the watched folder itself skipped, and events matched by watch id |
| `linenoise` | Patched to keep input typed ahead (`TCSADRAIN`), and to accept LF as Enter |

`src/cccc/sha256.c` comes from libscrypt, cut down to the digest, and is ordinary project
source.
