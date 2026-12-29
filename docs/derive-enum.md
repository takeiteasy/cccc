# Names of enum constants

`@to_string` and `@from_string` turn an enum value into its name and back:

```c
#include <cccc/derive.h>

@to_string
@from_string
typedef enum { RED, GREEN, BLUE } Color;

Color_to_string(GREEN);                 // "GREEN"

Color c;
if (Color_from_string("BLUE", &c))      // 0 on success
    puts("no such color");
```

| Mark | Gives |
|---|---|
| `@to_string` | `const char *E_to_string(E a)`, or `NULL` if no constant has the value |
| `@from_string` | `int E_from_string(const char *a, E *b)`: 0, or 1 if no constant has the name, and `*b` is left alone |

- `@text` stands for both. On a struct the marks give
  [its text](derive-text.md).
- The names are matched exactly, upper and lower case included.
- When several constants have the same value, `to_string` gives the first.
  `from_string` knows every name.
- The enum is defined at file scope and has a tag or a typedef that names it.
- `NULL` is not to be printed with `%s`. Check for it when a value can come from
  outside.

[`@dump`](derive.md#dump) prints the names of enum members without either mark, and
[JSON](derive-json.md) uses them too. For constants that are combined, see
[flags](derive-flags.md).

## In your own generators

`EnumToString(type, value)` and `EnumFromString(type, text, target)` build the
same function bodies in compile-time code:

```c
@comptime void make_names(void) {
    Type *type = GetType("Color");
    Obj  *fn   = MakeFunction("color_name", MakePointer(MakeConst(GetType("char"))));
    FnAddParam(fn, "color", type);
    PublishNode(fn);
    WithFn(fn) { FnSetBody(fn, EnumToString(type, MakeParamRef(fn, "color"))); }
}
make_names();
```

The first returns the name or `NULL`, the second returns 0 or 1.
