# Operators on Structs

`<cccc/operators.h>` lets a function be C's `+`, `==` or `[]` for a struct or
union.

```c
#include <cccc/operators.h>

typedef struct { float x, y; } Vec2;

@operator("+")
Vec2 vec2_add(Vec2 a, Vec2 b) { return (Vec2){a.x + b.x, a.y + b.y}; }

@operator("*")
Vec2 vec2_scale(Vec2 v, float k) { return (Vec2){v.x * k, v.y * k}; }

@operator("==")
bool vec2_eq(const Vec2 *a, const Vec2 *b) { return a->x == b->x && a->y == b->y; }

Vec2 c = a + b * 2;      // vec2_add(a, vec2_scale(b, 2))
c += a;                  // c = vec2_add(c, a)
if (c != a) { ... }      // !vec2_eq(&c, &a)
```

`--plugin=operators` includes the header in every input instead. A longer
example is `examples/operators/fraction.c`. For a spelling C does not have, such
as `**.`, see [custom operators](macros-operators.md). `@equals` and `@compare`
write `==` and `<=>` for you, [from the members](derive.md).

## Which operators

| Operators | Parameters | Result |
|---|---|---|
| `+` `-` | two, or one for the unary form | any |
| `*` `/` `%` `&` `\|` `^` `<<` `>>` | two | any |
| `==` `!=` `<` `<=` `>` `>=` | two | an integer or `bool` |
| `<=>` | two | a signed integer |
| `~` | one | any |
| `!` | one | a scalar |
| `[]` | the struct, then the index | [a pointer](#subscripts) |

These follow from the ones above and have no function of their own:

| Written | Means |
|---|---|
| `a += b`, and every other `op=` | `a = a + b`, with `a` evaluated once |
| `++a`, `a--` | `a = a + 1`, `a = a - 1` |
| `a != b` | `!(a == b)`, without a `!=` function |
| `a < b`, `<=`, `>`, `>=` | `(a <=> b) < 0` and so on, without a function of their own |

- For `op=`, `++` and `--`, the function returns the type of the left operand.
- `&&`, `||`, `,`, `=`, `->`, `.`, `?:`, calls, unary `*` and unary `&` cannot
  be overloaded.

## Operands

A parameter `T` takes the struct by value; `T *` or `const T *` takes its
address. Uses look the same.

- At least one parameter is a struct, a union or a pointer to one. In the use,
  that operand is the struct itself: arithmetic on a pointer keeps its meaning.
- A function whose operands match exactly is called. Otherwise the operand that
  is not a struct converts, like an argument: `v * 2` calls
  `vec2_scale(v, 2.0f)`.
- When several functions fit only by converting, the use is an error that lists
  them. Cast the operand to choose.
- The order counts. `2 * v` needs its own function, `Vec2 f(float k, Vec2 v)`.
- The left operand is evaluated before the right one.
- A temporary operand of a `T *` parameter is copied, so what the function
  writes to it is lost.
- An `_Atomic` struct can be an operand. `op=`, `++` and `--` on it are errors,
  because the update would not be atomic.

## Subscripts

The `[]` function returns a pointer, and `m[i]` is what it points to, so it can
be read, assigned and have its address taken:

```c
typedef struct { int len, *items; } List;

@operator("[]")
int *list_at(List *l, int i) {
    assert(i < l->len);
    return &l->items[i];
}

l[2] = 9;         // *list_at(&l, 2) = 9
l[2]++;
```

The index can have any type, such as `const char *` for a map.

## In the struct

With [`<cccc/methods.h>`](methods.md) included as well, an operator can be
written in the struct's body:

```c
#include <cccc/methods.h>
#include <cccc/operators.h>

typedef struct Num {
    int n;
    Num operator+(Num a, Num b) { return (Num){a.n + b.n}; }
    bool operator==(const Num *a, const Num *b) { return a->n == b->n; }
    int *operator[](Num *a, int i);       // defined elsewhere as Num_operator_index
} Num;
```

- It becomes the function `Num_operator_add`, which
  [links like a method](methods.md#functions-in-the-body): weak with a body,
  `static inline` when marked `inline`.
- One parameter is the struct or a pointer to it. `static` is an error.
- Each symbol has one function per number of parameters. Write others outside
  the struct with `@operator`.

| Symbols | Names end in |
|---|---|
| `+` `-` `*` `/` `%` | `add` `sub` `mul` `div` `mod` |
| unary `+` `-` `~` `!` | `pos` `neg` `compl` `not` |
| `&` `\|` `^` `<<` `>>` | `and` `or` `xor` `shl` `shr` |
| `==` `!=` `<` `<=` `>` `>=` `<=>` | `eq` `ne` `lt` `le` `gt` `ge` `cmp` |
| `[]` | `index` |

## Scope

- An operator applies from its declaration onward, in the input file it is
  written in. A header carries it to the files that include it.
- The attribute goes on a definition or a prototype, at file scope.
- Two functions for the same operator and operands are an error.
- Comptime code has its own: write the function inside a
  `#pragma cccc comptime` block ([macros.md](macros.md)).
- Native builds and lowered C contain the calls, so other compilers read them.

## Limitations

- A use is not a constant expression, so it cannot initialize a global.
- `a < b < c` compares the result of `a < b` with `c`, as in C.
