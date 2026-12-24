# Comptime Headers

A comptime file includes the API it uses; nothing is added for it.

```c
#include <cccc/reflection.h>

[[cccc::comptime]]
Node *answer(void) { return MakeIntLiteral(42); }
```

`<cccc/reflection.h>` is the whole API. A file that needs less includes a part:

| Header | Holds |
|---|---|
| `<cccc/comptime/handles.h>` | `Node`, `Type`, `Obj`, `Token` and the other handle types, and the kind enums |
| `<cccc/comptime/tokens.h>` | `Tokenize`, `Tok*`, cursors and readers |
| `<cccc/comptime/diag.h>` | Source locations, `MacroErrorAt`, `MacroReportAt`, `MacroNoteAt`, `MacroWarningAt`, `MacroUserWarningAt`[^warn] |
| `<cccc/comptime/types.h>` | Type, enum, member and global lookups (includes `ast.h`) |
| `<cccc/comptime/ast.h>` | Node builders, walkers, dumps and initializers |
| `<cccc/comptime/gen.h>` | Function, global, loop and type generation, attributes |
| `<cccc/comptime/macro.h>` | `Quote`, `Gensym`, `MacroExpand`, varargs, passes, comptime variables |

Every part includes `handles.h`, so a single part compiles on its own.

## Where headers come from

A `<cccc/...>` header is read from disk (an `-I` directory, then `./include`) and otherwise from the binary itself. A copied `cccc` works anywhere. A header you edit on disk wins.

## Rules

| Rule | Example |
|---|---|
| Include plainly or with the pragma | `#include <cccc/reflection.h>` and `#pragma cccc comptime include <cccc/reflection.h>` are equivalent; the header's text is a comptime block, so none of it reaches the runtime unit |
| Source macros stay out | `#define Node int` leaves the headers' own macros intact |
| Other cccc headers are plain includes | `#include <cccc/testing.h>`, `#include <cccc/building.h>` |

See also [macros-includes.md](macros-includes.md) for the include pragmas and [headers-native.md](headers-native.md#bundled-headers) for the full header list.

[^warn]: `MacroWarningAt` prints only with `-Wcccc-macro`. `MacroUserWarningAt` prints by default, becomes an error under `-Werror`, and is silenced by `-Wno-user-defined-warnings`.
