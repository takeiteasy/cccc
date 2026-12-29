# Methods

`<cccc/methods.h>` lets you call a function on a struct or union as `v.len()`
instead of `vec2_len(&v)`.

```c
#include <cccc/methods.h>
#include <math.h>

typedef struct Vec2 {
    float x, y;

    static Vec2 make(float x, float y) { return (Vec2){x, y}; }
    float len(const Vec2 *self) { return sqrtf(self->x * self->x + self->y * self->y); }
    void scale(Vec2 *self, float k);     // defined elsewhere as Vec2_scale
} Vec2;

@method(dot) float vec2_dot(const Vec2 *a, const Vec2 *b);

Vec2 v = Vec2.make(3, 4);
v.scale(2);                              // Vec2_scale(&v, 2)
float n = v.len() + v.dot(&v);
```

`--plugin=methods` includes the header in every input instead. A longer example
is `examples/methods/vec.c`.

| Write | To get |
|---|---|
| A function in the struct's body | the method of that name, a function `Vec2_len` |
| `T operator+(T a, T b)` in the body | an [operator](operators.md#in-the-struct), with `<cccc/operators.h>` |
| `@method` on a function | a method of its first parameter's type, under the function's own name |
| `@method(len)` | the same, called `len` |
| `static` in the body | a [static method](#static-methods), without a receiver |
| `@static_method(Vec2)`, `@static_method(Vec2, zero)` | the same for a function outside the struct |

A method is an ordinary C function with an ordinary name. `Vec2_len(&v)`, a
pointer to `Vec2_len` and a breakpoint on it all work, and other C code can call
it.

## Calls

The receiver is the function's first parameter:

| First parameter | `v.f(a)` | `p->f(a)` |
|---|---|---|
| `T *`, `const T *` | `f(&v, a)` | `f(p, a)` |
| `T` | `f(v, a)` | `f(*p, a)` |

- The receiver is evaluated once.
- Arguments, conversions and warnings are those of the plain call. A `T *`
  method on a `const` value gives the discarded-`const` warning.
- A temporary can be a receiver: `make().scale(2)`. A `T *` parameter then
  points to a copy, so what the method writes is lost unless it returns it.
- A member of that name wins: with `struct { int (*len)(int); }`, `h.len(1)`
  calls the member. The method is still reached as `T.len(&h)`.
- With [`<cccc/arguments.h>`](arguments.md), `v.scale(.k = 2)` names an argument
  and a parameter can have a default.
- Without a call, `v.len` is an error. Write the function's name to get a pointer.

## Functions in the body

The function is named after the typedef, or after the tag when there is no
typedef: `Vec2_len`, `Node_count`. The struct's layout does not change.

A body can use the whole struct, including `sizeof` and members and methods
that come later.

How the function links depends on how you write it, so a header with the struct
can be included by several files:

| Written | Function | In several files |
|---|---|---|
| With a body | weak | One copy. Host compilers do not inline a weak function |
| `inline` and a body | `static inline` | A copy per file, which the host can inline |
| Without a body | an ordinary prototype | Define `Vec2_scale` in one file |

Use `inline` for small methods called in hot code. Two different functions of
one weak name in different files are not reported: the linker keeps one.

A [custom attribute](macros-attributes.md) on a method runs once, after the
body, or on the declaration when there is no body. What it generates comes after
the struct, so the other methods cannot use it, unless its handler is a
[`before_body`](macros-attributes.md#before-the-body) one.

The struct must be at file scope and have a name, and the first parameter must
be that struct or a pointer to it. A struct inside a function cannot have
functions in its body.

## Static methods

To write `Vec2(1, 2)` instead, see [constructing structs](constructors.md).

A static method has no receiver and is called through the type: `Vec2.make(1, 2)`,
or `struct S.make()` for a tag. `v.make()` is an error.

Every method can be called this way, with the arguments as written:
`Vec2.len(&v)`. A local variable with the type's name hides the type, as in C.

## From compile-time code

`RegisterMethod(fn, type, name)` and `RegisterStaticMethod(fn, type, name)` do
what the attributes do, for functions a comptime library generates
([registration APIs](macros-api.md#registration-apis)).

A method call works in a `Quote`, but not in the body of a comptime function,
which is a separate program.

## Limitations

- One name per type: methods are not overloaded.
- Parameters have default values only with
  [`<cccc/arguments.h>`](arguments.md).
