# Keyed arguments and defaults

`<cccc/arguments.h>` lets a call name its arguments, and leave out those whose
parameter has a default.

```c
#include <cccc/arguments.h>

int open_window(const char *title, int w @default(640), int h @default(w * 3 / 4));

open_window("a");                  // 640 x 480
open_window("b", 800);             // 800 x 600
open_window("c", .h = 100);        // 640 x 100
open_window(.w = 320, .title = "d");
```

`--plugin=arguments` includes the header in every input instead. A longer
example is `examples/arguments/window.c`. One include
covers all the files of a command, but a file compiled on its own needs its own.

Both work for functions and [methods](methods.md), as in `v.scale(.k = 2)` and
`Vec2.make(.y = 1, .x = 2)`. Every call becomes an ordinary C call with all its
arguments, so the function itself does not change.

## Keyed arguments

| Rule | Error |
|---|---|
| Keys come after the positional arguments | `f(.a = 1, 2)` |
| A parameter gets one argument | `f(1, .a = 2)`, `f(.a = 1, .a = 2)` |
| The key is the name of a parameter | `f(.nope = 1)` |

- The names are those of the first declaration that writes them:
  `int f(int, int); int f(int a, int b);` has `a` and `b`.
- The order of the keys does not matter to the function. Do not rely on the
  order in which the values are evaluated: C leaves that open for any call.
- Conversions and warnings are those of the plain call.

## Defaults

`@default(expr)` after a parameter's name supplies the argument of a call that
leaves it out.

- Every parameter after it needs a default too.
- The value is evaluated at each call that needs it, not once.
- Names in it are looked up at file scope, so a local of the caller never
  changes it. It may also use the parameters before it:

```c
int area(int w, int h @default(w));

area(next());                      // next() runs once; h is the same value
```

- It is visible from the declaration on, so put it in the header. The definition
  may leave it out or repeat it unchanged; a different one is an error.
- A default that uses a parameter needs a call inside a function, because the
  arguments are stored first.[^temporaries]

## Limitations

- Keys and defaults need a direct call. Through a function pointer or a block,
  every argument is written in order.
- They do not apply to `[[cccc::comptime]]` functions, to calls in comptime code
  or to a call with a `$@` list. The extra arguments of a variadic function have no name.
- A default cannot use a pointer whose own mark names a parameter, such as
  `int *@count(n) p`, or a struct with a `const` member.
- `@default` on a struct member is an error (#330).

[^temporaries]: The arguments up to the last parameter a default uses are stored
    in temporaries, in order: `area(x)` becomes `(t = x, area(t, t))`. The kinds
    of argument a default cannot use stay in the call.
