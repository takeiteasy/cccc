# Ordering structs

`@compare` compares two structs member by member, in the order they are
declared:

```c
#include <cccc/derive/compare.h>

@compare
typedef struct {
    int major, minor;
    char tag[8];
} Version;

Version a = {1, 2, "rc1"}, b = {1, 10, ""};
a < b;                                 // true: 2 < 10
a <=> b;                               // -1
Version_compare(&a, &b);               // -1, also a.compare(&b)
```

`<`, `<=`, `>`, `>=` and `<=>` are defined, `==` is not: `@ordered` is `@compare`
and [`@equals`](derive-equality.md). See [derive.md](derive.md) for pointers,
struct members and members that have to be left out.

## Sorting

```c
static int by_version(const void *a, const void *b) {
    return Version_compare(a, b);
}

qsort(list, count, sizeof *list, by_version);
```

## Choosing the order

```c
@compare
typedef struct {
    int         id;
    int         priority @compare_order(1) @compare_desc;
    const char *name @content @compare_order(2);
    int         cache @skip("equals");
} Task;                                // by priority, highest first, then name, id
```

| Mark | Meaning |
|---|---|
| `@compare_order(n)` | Compared before members without it, lowest `n` first. The same `n` keeps the order of declaration |
| `@compare_desc` | The largest value first |
| `@skip("equals")` | Not compared |

## How members are ordered

| Member | Order |
|---|---|
| Integer, enum, `bool`, bit-field | By value |
| `float`, `double` | By value; a `NaN` after every number, and level with another `NaN` |
| `char` array, string | Byte by byte as `unsigned char`, up to the first zero |
| Other array | The first element that differs decides |
| `@content` or `@owned` | `NULL` first, then what it points to; of two arrays where one begins with the other, the shorter one |
| Struct | Its own `<=>`, else its members |
| Unmarked pointer | An error, as addresses have no useful order |

`a <=> b` is 0 for two structs that hold a `NaN` in the same place, though
`a == b` is false. This keeps sorting well defined.

A member whose type has a hand-written `==` needs its own `<=>` too. Otherwise
values that are equal there could be ordered differently.
