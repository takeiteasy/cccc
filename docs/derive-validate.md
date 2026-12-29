# Ranges

`@range(min, max)` on a member says which values it may have. `@validate` finds a
member that breaks its range, and `@clamp` moves it back:

```c
#include <cccc/derive.h>

@validate
@clamp
typedef struct {
    int   port  @range(1, 65535);
    float gain  @range(0, 1.5);
    int   bits : 4 @range(-3, 3);
    short grid[2][3] @range(0, 100);   // each element
    char  name[16];                    // anything
} Settings;

Settings s = {.port = 70000, .gain = 1};
const char *bad = s.validate();        // "port"
if (bad)
    printf("%s is out of range\n", bad);
s.clamp();                             // port is 65535
s.validate();                          // NULL
```

| Mark | Gives |
|---|---|
| `@validate` | `const char *T_validate(const T *a)`: the first member that is out of range, or `NULL` |
| `@clamp` | `void T_clamp(T *a)`: a member below its range gets `min`, one above it `max` |

The marks are in `<cccc/derive/validate.h>`, part of [`<cccc/derive.h>`](derive.md).

> `validate` returns a problem, so `if (s.validate())` means that something is
> wrong.

## Where a range is checked

| | Out of range |
|---|---|
| `s.validate()` | The name of the member |
| Reading [JSON](derive-json.md), [text](derive-text.md) or [bytes](derive-binary.md) | An error at the position of the number, and the struct is left alone |
| A [setter](derive-accessors.md), `s.set_port(70000)` | `false`, and the member is left alone |
| `s.port = 70000`, `Settings(70000)` | Not checked |
| A [default](constructors.md#default-values) that fills a gap in what is read | Not checked |

## The range

- Both ends are included.
- They are constants: numbers, enum constants, `sizeof`, or an expression of those.
- For an integer, an enum or a bit-field they are whole numbers that the member can
  hold.
- For a `float` they are converted to `float` first, so `0.1f` is in
  `@range(0, 0.1)`.
- NaN is out of every range. `clamp` replaces it by `min`.

A pointer needs [`@owned` or `@content`](derive.md#pointers), and the range is that of
what it points to: `int *scores @owned(n) @range(0, 10);`.

`bool`, `_Atomic`, `_Complex`, vector and `char` array members take no range.

## Struct members

The ranges in a member that is itself a struct are checked too. The inner struct
needs no mark:

```c
typedef struct {
    int level @range(0, 5);
} Channel;

@validate
typedef struct {
    Channel main, extra[2];
} Mixer;

Mixer m = {.extra[1].level = 9};
m.validate();                          // "extra[].level"
```

A method `validate` or `clamp` of your own on the inner type is called instead, for a
rule that a range cannot express:

```c
@method(validate) const char *span_check(const Span *s) {
    return s->low <= s->high ? NULL : "low";
}
```

The outer `validate` then gives the name of the member, not what the method
returned. Declare the method, with `<cccc/methods.h>`, before the outer struct.

A struct that leads back to itself, such as a list, gives the name of the pointer,
`"next"`. A struct that is defined later in the file needs the mark itself.

## What is refused

| Member | Why |
|---|---|
| One with a range in a union | Nothing says which member is set |
| For `@clamp`, one that is `const` | It cannot be moved |

`@skip("validate")` leaves a member out of both. It is still checked when it is read.
