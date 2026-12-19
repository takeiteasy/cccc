# Comptime Helpers

Helper functions and comptime blocks. Routing headers and mode-conditional directives are in [macros-includes.md](macros-includes.md).

## Helpers

Every `[[cccc::comptime]]` function is callable from user code; a plain helper used only by other comptime functions takes the same attribute. All of them compile together, so they can call each other whatever the order.[^inline-type] `__attribute__((comptime))` is the GNU spelling.

```c
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] int plus_one(int n) { return n + 1; }

[[cccc::comptime]] Node *make_value(void) {
    return MakeIntLiteral(plus_one(41));
}

int main(void) { return make_value(); }
```

The old `[[cccc::macro]]` and `__attribute__((macro))` are errors that point to `comptime`.

## Comptime blocks

`#pragma cccc comptime begin` / `end` makes every declaration in between implicitly comptime:

```c
#pragma cccc comptime begin
#include <locale.h>            // comptime-only inside the block
int point_width(void) {
    struct lconv *lc = localeconv();
    return (int)__builtin_strlen(lc->decimal_point);
}
int helper = 7;                // a comptime variable
#pragma cccc comptime end

int main(void) { ... }         // back to runtime code
```

Calls that touch files, processes or the environment need a `--comptime-allow` class ([comptime-policy.md](comptime-policy.md)).

| Inside a block | Treated as |
|---|---|
| Function definitions | `[[cccc::comptime]]` |
| Variable declarations | Comptime variables |
| Type definitions, typedefs and `static_assert` | Runtime code[^block-runtime] |
| `#include` | Comptime-only, invisible to runtime code |
| Directives in an emit block | Copied to generated output |
| `#pragma cccc emit begin ... end` | A runtime escape block, at file scope or inside a comptime block ([macros-emit.md](macros-emit.md#emit-blocks)) |
| Explicit `[[cccc::comptime]]` | Respected; explicit attributes win |

Comptime and emit contexts may alternate, but a second `comptime begin` inside a comptime context (or `emit begin` inside emit) is an error.

### Bare form

Omit `begin` to make everything from the pragma to the end of the file comptime. No `end` is allowed.

```c
#include <stdio.h>
#pragma cccc comptime include <locale.h>

#pragma cccc comptime       // comptime from here to EOF

int point_width(void) { ... }
int scale = 3;

point_width();                 // file-scope macro call
```

### Headers

A `comptime begin` in a header with no `end` is closed when the header ends and reports `-Wcomptime-block-leak`. The bare form never does.

[^inline-type]: A function whose return type defines a struct, union or enum (`struct S { int x; } f(void)`) is visible only after its definition, as in C.
[^block-runtime]: These cannot name what only comptime code sees, such as a header the block includes or a comptime variable.
