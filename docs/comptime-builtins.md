# Comptime Builtins

Contributor notes: how comptime builtins are declared and registered.

The macro API is for comptime code. A comptime file includes it with
`#include <cccc/reflection.h>` ([macros-headers.md](macros-headers.md));
a plain `#include` outside comptime is an error.

`include/cccc/reflection.h` is an umbrella over the parts in `include/cccc/comptime/`,
which are the single source of truth for every comptime builtin's C signature. `src/cccc/reflection.c`, `macros.c` and `syntax.c` include its
prototypes (`CCCC_REFLECTION_PROTOTYPES_ONLY` hides the parts only comptime code
uses), so a definition that drifts from its prototype is a compile error.

A builtin is registered by one line above its definition:

```c
CC_BUILTIN(__builtin_ast_type_size, 1);
int __builtin_ast_type_size(Type *ty) { ... }
```

| Macro | Use |
|---|---|
| `CC_BUILTIN(fn, n)` | `n` arguments, integer or pointer return |
| `CC_BUILTIN_VARIADIC(fn, n)` | `n` fixed arguments before `...` |
| `CC_BUILTIN_DOUBLE(fn, n)` | `n` arguments, `double` return |
| `CC_BUILTIN_CSTR(fn, n)` | `n` arguments, host `const char *` return (comptime receives a VM-heap copy) |
| `CC_BUILTIN_NODES(fn, n)` | `n` arguments, host `Node *` array return (comptime receives a VM-heap copy) |

Adding a builtin means a prototype in the part that fits (`comptime/ast.h`, `types.h`, ...), the definition in
`src/cccc/reflection.c` (or `src/cccc/macros.c`, for the few that need direct compiler
state), and its `CC_BUILTIN` line. The [driver API](driver.md) is the exception: its
prototypes are in `include/cccc/driver.h` and its definitions in `src/cccc/driver.c`,
with `Unit` and `Program` as their own handle kinds (`CC_H_UNIT`, `CC_H_PROGRAM`).

A parameter that points at handles (`Node **`) is an input array, and every element
is checked before the call. Declare an array the builtin fills as `void *`, give it
a `w@N*=8` row in `SPECS` (`src/cccc/comptime_args.c`), and register each handle
written with `cccc_comptime_handle_add`.

`comptime/handles.h` also hand-copies three of the compiler's internal enums for
macro code to use: `TypeKind` (`TK_*`), `NodeKind` (`NK_*`, one per `ND_*`),
and `AttrTargetKind` (`ATTR_TARGET_*`). Their numeric values must match
`TypeKind`/`NodeKind` (`src/core/ast.h`) and `AttrTargetKind` (`src/core/compiler_types.h`) exactly.
`tests/host/test_reflection_node_kinds.c` checks `NodeKind`; a new `ND_*` kind
needs an `NK_*` twin in `comptime/handles.h`, a row in that test, and a name in
`reflection_enum_names` in `src/cccc/macros.c`.
