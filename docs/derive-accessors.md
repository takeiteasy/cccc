# Getters and setters

`@accessors` writes a function to read and one to write each member:

```c
#include <cccc/derive.h>
#include <stdlib.h>
#include <string.h>

@accessors
@destroy
typedef struct {
    int   port @range(1, 65535);
    bool  verbose;
    char *name @owned;
} Server;

Server s = {0};
s.set_verbose(true);
if (!s.set_port(70000))                // false: out of range, port is still 0
    puts("no such port");
s.set_name(strdup("one"));
s.set_name(strdup("two"));             // frees "one"
puts(s.get_name());
s.destroy();
```

| Mark | Gives, for a member `x` |
|---|---|
| `@getters` | `X T_get_x(const T *a)`, called as `a.get_x()` |
| `@setters` | `void T_set_x(T *a, X b)`, called as `a.set_x(b)` |
| `@accessors` | Both |

The marks are in `<cccc/derive/accessors.h>`, part of [`<cccc/derive.h>`](derive.md),
and go on a struct or a union. Members of an anonymous struct or union count as members
of the outer one. `@skip("accessors")` leaves a member out.

## Getters

| Member | Result |
|---|---|
| Number, enum, bit-field, pointer, struct | The value |
| Array | A pointer to its first element, `const` |
| `@owned` pointer | The pointer, to `const` |
| `@owned @free_with(f)` pointer, such as a `FILE *` | The pointer as it is |
| Struct that [owns something](derive-lifecycle.md) | A pointer to the member, `const` |

## Setters

| Member | What `set_x` does |
|---|---|
| Number, enum, bit-field, pointer, struct | Assigns the value |
| Array `T x[N]` | Copies `N` elements from a `const T *` |
| With a [`@range`](derive-validate.md), or a struct or array with one inside | Returns `bool`. Out of range, it is `false` and nothing changes |
| `@owned` pointer | Frees what the member had, and takes the new pointer |
| `@owned(n)`, `@content(n)` or `@count(n)` pointer | `set_x(pointer, n)` sets both |

A range inside what a pointer leads to is not looked at, only that of the member itself
and of its length.

### Owned members

```c
@accessors
@destroy
typedef struct {
    int  n @range(0, 100);
    int *scores @owned(n);
} Team;

team.set_scores(malloc(3 * sizeof(int)), 3);   // the old array is freed
team.set_scores(NULL, 0);
```

- The setter owns the pointer from the call on. When it refuses the value, it frees
  that and keeps the old one.
- The member has to be `NULL` or valid before the first call.
- Setting the pointer that is there already frees nothing. With a smaller length, what
  the elements after the new end own is freed.
- A pointer to the struct's own type needs [`@destroy`](derive-lifecycle.md) on the
  struct, or a `destroy` of your own.

> The new value must not depend on the old one. `a.set_next(a.next->next)` frees the
> node it was read from, with all that it owns. Take the rest out first:
>
> ```c
> Node *rest = a.next->next;
> a.next->next = NULL;
> a.set_next(rest);
> ```
>
> Likewise, after `p = realloc(a.data, size)` assign `a.data = p` directly.

### Members without a setter

- `const` ones, and arrays and structs with something `const` or `_Atomic` elements
  inside
- An array without a length, `int x[];`
- The length of a pointer. It is set along with that pointer
- A pointer whose length is a bit-field or `const`
- An `@owned` member of a union, as nothing says which member is set
- A struct or an array whose elements own something
- A checked pointer with `@bounds` or `@byte_count`

Two pointers with the same length are an error, unless one of them is left out. So is
a vector.

The functions are weak, so the host compiler does not inline them. Where speed matters,
read the member itself.
