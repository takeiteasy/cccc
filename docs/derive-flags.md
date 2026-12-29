# Flags

`@bitflags` gives an enum whose constants are bits a function for each thing you do with
them:

```c
#include <cccc/derive.h>

@bitflags
typedef enum { NONE = 0, READ = 1, WRITE = 2, RUN = 4, EDIT = READ | WRITE } Perm;

Perm p = Perm_set(NONE, READ);
p = Perm_toggle(p, RUN);
Perm_has(p, EDIT);                     // false: WRITE is missing

char text[64];
Perm_format(p, text, sizeof text);     // "READ|RUN"
```

| Function | Result |
|---|---|
| `E E_set(E a, E b)` | `a` with the bits of `b` |
| `E E_clear(E a, E b)` | `a` without them |
| `E E_toggle(E a, E b)` | `a` with them flipped |
| `bool E_has(E a, E b)` | Whether `a` has all of them |
| `size_t E_format(E a, char *b, size_t c)` | The names, and the length all of the text needs, without the final zero |

The mark is in `<cccc/derive/flags.h>`, part of [`<cccc/derive.h>`](derive.md). These
are plain functions, as an enum has no methods. The first three return the new value and
change nothing.

## Names

Constants that stand for more bits come first, so `READ | WRITE` is `EDIT`. Zero is the
constant with that value, or `0`. `E_format` adds bits that have no name as a number:
`EDIT|0x40`.

A struct with such a member shows the names as well:

| | `perm = (Perm)5` | A bit without a name |
|---|---|---|
| [`@dump`](derive.md#dump), [`@to_string`](derive-text.md) | `perm = READ\|RUN` | `perm = 65` |
| [`@to_json`](derive-json.md) | `"perm":"READ\|RUN"` | `"perm":65` |

`@from_string` and `@from_json` read names joined by `|` in any order, with spaces
around them if you like, or the number. An unknown name is a mistake.

`@to_string` and `@from_string` on the enum itself know [single
constants](derive-enum.md) only.

## Rules

- The enum has a tag or a typedef that names it, and the mark is on its definition.
- No constant is negative.
- Every bit has a constant of its own. `{A = 1, B = 6}` is an error.
- Give an enum that uses the highest bit an unsigned type:
  `enum Bits : unsigned long long { TOP = 1ull << 63 };`.
