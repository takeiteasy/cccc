# Include Blocks and Mode Macros

Choose which context a header reaches with `#pragma cccc` blocks, and gate directives on `cccc build` or `cccc --testing` with the mode macros.

## Include blocks

| Where the `#include` is | Runtime | Comptime |
|---|---|---|
| Plain | yes | declarations on demand; `#define`s from the file |
| In a `comptime` block | no | yes |
| In a `shared` block | yes | yes |
| In an `emit` block | no (generated output only) | no |

A plain `#include`'s types, tags, prototypes and enum constants already reach comptime on demand ([macros-execution.md](macros-execution.md#what-comptime-code-can-see)), except from system headers. A block is needed for a system header, and to keep a comptime-only header out of the runtime unit.

a native build re-emits a plain `#include` line for the downstream compiler; a file that includes headers in a `comptime` or `shared` block is never re-emitted that way.

### `comptime` block

The header and its types exist only in the comptime unit:

```c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <locale.h>
#pragma cccc comptime end

[[cccc::comptime]]
int lconv_nonempty(void) {
    return (int)sizeof(struct lconv) > 0;   // struct lconv is available here
}

int main(void) {                      // struct lconv is NOT defined here
    return lconv_nonempty() ? 42 : 1;
}
```

A block cannot nest, and must close in the file that opened it. Declarations inside it that carry no attribute are extracted as comptime code.

### `shared` block

The header is in both:

```c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include <locale.h>
#pragma cccc shared end

[[cccc::comptime]]
int lconv_nonempty(void) { return (int)sizeof(struct lconv) > 0; }

int main(void) {
    struct lconv l;      // also available at runtime
    (void)l;
    return lconv_nonempty() ? 42 : 1;
}
```

An extra input file (a comptime-support module) contributes no directives to `--emit=lowered` output; a `shared` block opts its includes in.

An opaque-handle idiom (`typedef struct Foo Foo;`) works in a `shared` header, including alongside comptime functions:

```c
/* handle.h */
typedef struct Foo Foo;
Foo *foo_make(void);
```

```c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include "handle.h"
#pragma cccc shared end

[[cccc::comptime]]
Node *check(void) { return MakeIntLiteral(0); }

int main(void) {
    Foo *f = foo_make();
    (void)f;
    return check();
}
```

### One-line form

A single include needs no `begin`/`end`:

```c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared include "handle.h"
```

Each means the same as its block around one `#include`. There is no `emit`
form: a plain `#include` already reaches generated output.

### `emit` block

Directives in an `emit` block go to serialized output only; see [macros-emit.md](macros-emit.md#emit-blocks).

## Macros

A file-scope `#define` is visible to comptime function bodies. A `#define` inside one comptime function body stays local to it ([macros-execution.md](macros-execution.md#macro-isolation)).

## Mode macros

`__CCCC_BUILD_MODE__` is defined under `cccc build` and `__CCCC_TEST_MODE__` under `cccc --testing`. Guard any directive on them:

```c
#ifdef __CCCC_BUILD_MODE__
#  define BUILD_JOBS 8
#endif

#ifdef __CCCC_TEST_MODE__
#  include "test_helpers.h"
#endif
```

`__CCCC_COMP_MODE__` is defined under every other command.
