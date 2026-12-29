# Comparing and hashing structs

`@equals` defines `==` for a struct, and `@hash` a hash that fits it:

```c
#include <cccc/derive/equality.h>

@equals
@hash
typedef struct {
    int  x, y;
    char label[8];
} Point;

if (a == b)                            // or a.equals(&b), Point_equals(&a, &b)
    assert(a.hash() == b.hash());      // or Point_hash(&a), an unsigned long long
```

`@hashable` is both. See [derive.md](derive.md) for pointers, struct members and
members that have to be left out.

## What is compared

| Member | Equal when |
|---|---|
| Integer, enum, `bool`, bit-field | The values are |
| `float`, `double`, `_Complex` | `==` says so: `0.0` equals `-0.0`, and a `NaN` nothing, itself included |
| `char` array | The strings are, up to the first zero |
| Other array | Every element is |
| Pointer | The addresses are, or [what they lead to](derive.md#pointers) with `@content` or `@owned` |
| Struct | Its own `==` says so, else all its members are equal |

Padding between members never counts, unlike with `memcmp`.

`@skip("equals")` leaves a member out, for a cache or a counter. The length of an
array is compared even when its member is left out.

## Hashes

Equal structs have equal hashes. The hash follows `@equals`: it leaves out the
same members, and `0.0` and `-0.0` hash alike.

- It is meant for hash tables, not for security. Someone who chooses the values
  can produce collisions.
- Do not store it in a file. The value of an unmarked pointer differs in each
  run.
- A member whose type has a hand-written `==` needs a method `hash` on that type
  as well, or `@hash` is an error: values that are equal there could hash
  differently.

```c
@operator("==")
bool name_equals(Name a, Name b);      // ignores case

@method(hash)
unsigned long long name_hash(const Name *n);
```
