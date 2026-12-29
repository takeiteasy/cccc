# What the libraries cost

Most of the bundled libraries add nothing to the program. The compiler turns `a + b` or
`v.dot(w)` into an ordinary call before your native compiler sees it, which then
optimises it like any other C:

```c
#include <cccc/methods.h>
#include <cccc/operators.h>

typedef struct { float x, y; } Vec2;

@method(dot) static inline float vec2_dot(Vec2 a, Vec2 b) {
    return a.x * b.x + a.y * b.y;
}
@operator("+") static inline Vec2 vec2_add(Vec2 a, Vec2 b) {
    return (Vec2){a.x + b.x, a.y + b.y};
}

float work(Vec2 a, Vec2 b) { return (a + b).dot(b); }
```

`work` compiles to the same machine code as `vec2_dot(vec2_add(a, b), b)`.
`tests/smoke/library_cost.sh` compares such functions with plain C, instruction by
instruction at `-O2`.

## While the program runs

This is about native builds. Under `cccc run` every call has a cost, as in any
interpreter.

| Library | Adds |
|---|---|
| [Methods](methods.md), [operators](operators.md), [arguments](arguments.md), [constructors](constructors.md) | Nothing beyond the function you wrote. Make small ones `static inline`, or `inline` in a struct's body |
| [Borrow checker](borrow.md) | Nothing. It only runs while compiling |
| [`new` and `delete`](new.md) | A `malloc` and a `free` |
| [Generated functions](derive.md) | A call each. They are weak functions, so the host compiler does not inline them |
| [Checked pointers](checked-pointers.md), [safe-c](safec.md) | A check at each access that is not known to be in bounds |

Two of these can matter in a hot loop:

- **A method with a body in a struct, without `inline`**, is weak too, and so are getters
  and setters. Write `inline`, or read the member itself.
- **A checked array in a tight loop** keeps the host compiler from using vector
  instructions. Adding up an `int` array took about six times as long as the plain loop
  with gcc-16 on an M1.[^sum] Leave the marks off the one loop where that
  counts.

[^sum]: 4,096 elements, 200,000 times at `-O2`: 1.9 s against 0.33 s.

## In the binary

| Included, but not used | Code added |
|---|---|
| Methods, operators, arguments, constructors, `new`, borrow checker | None |
| Checked pointers, safe-c | About 2 KB |
| `<cccc/derive.h>` | About 10 KB |
| `<cccc/derive/equality.h>` | Less than 1 KB |

On macOS, `cccc file.c -- -Wl,-dead_strip` removes the unused part.

## While compiling

The libraries are comptime code, which is compiled in each file that includes them:

| Library | Added to each file that includes it[^time] |
|---|---|
| Methods, operators, arguments, constructors | 4 to 7 ms |
| `new` and `delete` | 11 ms |
| `<cccc/derive/equality.h>` | 19 ms |
| `<cccc/derive/json.h>` | 51 ms |
| `<cccc/derive.h>` | 84 ms |
| Borrow checker, checked pointers | 105 ms each |
| safe-c, which includes both | 236 ms |

[^time]: Median of 21 runs on an M1 with a release build of cccc, for an empty program.
    The same program with `<stdio.h>` takes 11 ms.

Include the header of one family instead of `<cccc/derive.h>` when compile time matters.
