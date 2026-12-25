# safe-c marks

`<cccc/safec.h>` gives the pointer marks of
[safe-c](https://github.com/safe-c-project/safe-c) a meaning in cccc.
[Checked pointers](checked-pointers.md) check the bounds when the program runs,
and the [borrow checker](borrow.md) checks ownership when it is compiled.

```c
#include <cccc/safec.h>

struct shelf {
    char *_Owned _Nullable label;
    int *__counted_by(count) items;
    size_t count;
};

int item(const struct shelf *s, size_t i) {
    return s->items[i];                 // traps unless i < s->count
}

void clear_label(struct shelf *s) {
    char *label = _Take(s->label);      // s->label is null from here on
    free(label);
}
```

`--plugin=safec` includes the header in every input instead. A longer example is
`examples/safec/inventory.c`.

## How strict it is

The header brings safe-c's spellings, not its guarantee. safe-c refuses what it
cannot prove. cccc, by default:

| | safe-c | `<cccc/safec.h>` |
|---|---|---|
| A pointer without a mark | Not null, one element | Not checked |
| An index that may be out of range | Refused unless checked or proven | Checked when run |
| A use after free on every path | Refused | Refused |
| A use after free on some path | Refused | Accepted |
| A `_Nullable` pointer used without a test | Refused | Accepted |

[`@borrowed`](borrow-strict.md) code is held to stricter rules, for one function
or for the rest of a file:

```c
#pragma cccc borrowed begin
// ownership that cannot be proven is an error here
#pragma cccc borrowed end
```

## Marks that are checked

| safe-c | cccc |
|---|---|
| `__single` | [`@single`](checked-pointers.md) |
| `__counted_by(n)`, `__counted_by_or_null(n)` | `@array @count(n)` |
| `__sized_by(n)`, `__sized_by_or_null(n)` | `@array @byte_count(n)` |
| `__ended_by(end)` | `@array @bounds(p, end)` for the pointer `p` it marks[^ended] |
| `__null_terminated`, `__terminated_by(0)` | `@ntarray` |
| `_Owned` | [`@owned`](borrow.md) |
| `_Nullable` | `@nullable` |
| `_Noescape` | `@noescape` |
| `__unsafe` | `@unsafe` |

A null pointer passes with any count in both spellings, `_or_null` or not.

## Expressions

| Macro | Does |
|---|---|
| `_Take(place)` | Gives the pointer in `place` and sets `place` to null. `place` may not call, assign or step |
| `_Set(p, n, new_p, new_n)` | Stores a pointer and its count together |
| `_Slice(type, name, p, start, n)` | Declares `name`, checked to `n` elements from `p + start`, and its count `name_n` |
| `__unsafe_forge_bidi_indexable(type, p, size)` | `p` with `size` bytes that are trusted |
| `__unsafe_forge_single(type, p)`, `__unsafe_forge_null_terminated(type, p)` | A plain cast |
| `__null_terminated_to_indexable(p)`, `__unsafe_null_terminated_to_indexable(p)`, `__unsafe_null_terminated_from_indexable(p, ...)` | `p` itself, with the bounds it has |

## Marks that are not checked

These ask for a check cccc does not make. Each is accepted and reported once:

```
queue.c:9:     int length _Guarded_by(lock);
                          ^ warning: '_Guarded_by' is not checked [-Wattributes]
```

`_Empties`, `_Guarded_by`, `_In_pool`, `_In_pool_of`, `_Pre`, `_Private`,
`_Pt_guarded_by`, `_Requires`, `_Resets_pool`, `_Send`, `_Static`, `_Tagged_by`,
`_Until_next_call`, `_View`, `__bounds_proven`, `__terminated_by(value)` for a
value other than 0, and the function named in `_Owned_by(function)`, which
otherwise means `_Owned`.

`--plugin-opt=safec=quiet` turns the warnings off.

These are accepted silently, because they relax a rule cccc does not have or
only help one of the marks above: `_Acquires`, `_Capability`,
`_No_bounds_checks`, `_Nonnull`, `_Null_unspecified`, `_Releases`, `_Unchecked`,
`_When`, `_Zeroed`, `__bidi_indexable`, `__bounds_unproven`, `__indexable`,
`__unsafe_indexable`.

## With a copy of safe-c's header

Projects often carry a copy of safe-c's own `safec.h`, which defines every mark
as nothing for other compilers. Include `<cccc/safec.h>` before or after it, or
use `--plugin=safec`: cccc's definitions win either way.

## Limitations

| Not accepted | Instead |
|---|---|
| A mark inside a cast, `sizeof` or `_Generic`, `(char *_Nullable)p` | Leave the mark out |
| A mark after a qualifier, `char *const _Nullable p` | Mark first, `char *_Nullable const p` |
| `__counted_by(n)` between an array's brackets, `int v[__counted_by(n)]` | A pointer, `int *__counted_by(n) v` |

[^ended]: The pointer needs a name. On an unnamed parameter or a function's result `__ended_by` is not checked, and is [reported](#marks-that-are-not-checked).
