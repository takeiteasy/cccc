# Constructing structs

`<cccc/constructors.h>` builds a struct or union by calling its type:

```c
#include <cccc/constructors.h>

typedef struct {
    float x, y = 0;
} Vec2;

Vec2 a      = Vec2(3, 4);
Vec2 b      = Vec2(3);                 // y is 0
Vec2 c      = Vec2(.y = 1, .x = 2);
Vec2 origin = Vec2(0);                 // also at file scope
```

Every struct and union with a typedef can be built this way; it needs no mark.
`Vec2(3, 4)` is the literal `(Vec2){3, 4}`, with one difference: a member
without a value or a default is an error. After you add a member, the compiler
lists every place that has to set it.

`--plugin=constructors` includes the header in every input instead. It includes
[`<cccc/arguments.h>`](arguments.md), so functions take keys and defaults too. A
longer example is `examples/constructors/shapes.c`. For a struct on the heap, see
[`new Vec2(3, 4)`](new.md).

## Arguments

Positional arguments come first, in the order of the members, then keys.

| Member | Argument |
|---|---|
| Scalar | A value |
| Struct or union | A value of its type, `Line(Vec2(0, 0), Vec2(1, 1))`, or a braced list, `Line({0, 0}, {1, 1})` |
| Array | A braced list, or a string for a character array. A `char *` does not fit |
| Members of an anonymous struct | Given like direct members |
| Union, or an anonymous union | One value: by position its first member, or any member by key |
| Unnamed bit-field, flexible array | None |

```c
typedef struct {
    int kind;
    union {
        int   radius;
        float side;
    };
} Shape;

Shape s = Shape(1, 5);                 // radius
Shape t = Shape(2, .side = 1.5f);
```

A union whose first member is an anonymous struct takes the members of that
struct: with `union { struct { float x, y; }; float v[2]; }`, both `T(1, 2)` and
`T(.v = {1, 2})` work.

## Default values

`int y = 0;` and `int y @default(0);` in a struct mean the same.

```c
typedef struct {
    char title[16] = "untitled";
    int  tags[4] @default({});
    int  id        = next_id();        // called for each Window(...)
    int  width;
} Window;

Window w = Window(.width = 80);
```

- Only `T(...)` uses them. `T v;`, `T v = {};` and `(T){...}` do not, unlike in
  C++.
- Names are looked up at file scope. A default cannot name another member.
- A member without a default may follow one that has it. Give it by key.
- A struct member needs a default of its own. Those of its members do not
  count: write `Vec2 pos = Vec2(0);`.
- In a union, one member may have a default.
- [`@from_json`](derive-json.md#optional-members) and
  [`@from_string`](derive-text.md#reading) use it for a member that is missing
  in the text.

## Your own constructor

`@ctor` makes `T(...)` call a function that returns `T`:

```c
typedef struct {
    int numerator, denominator;
} Ratio;

@ctor Ratio ratio_make(int n, int d @default(1)) {
    return (Ratio){n / gcd(n, d), d / gcd(n, d)};
}

Ratio half = Ratio(4, 8);              // ratio_make(4, 8), inside a function
```

- The arguments are those of the function, with its own keys and defaults. The
  members' defaults do not apply.
- A type has one constructor. For others, use
  [static methods](methods.md), such as `Ratio.parse("1/2")`.
- Declare it before the first `Ratio(...)`, best next to the type.
- Inside it, write `(Ratio){...}`: `Ratio(...)` would call it again.
- A call is not a constant, so a global cannot be initialized with it.

## Where C reads something else

No valid C changes its meaning:

| Code | Meaning |
|---|---|
| `Vec2(v);` as a statement | Declares `v` |
| `(Vec2(x)).y`, `sizeof(Vec2(1, 2))` | A construction |
| `sizeof(Vec2(int))`, `sizeof(Vec2())` | A function type |

A variable or macro named like the type hides it, as usual.

## Limitations

- Only typedef names: `struct S(...)` is an error.
- `T(...)` works in a `Quote`, but not in the body of a comptime function or
  with a `$@` list.
