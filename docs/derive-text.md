# A struct as text, and back

`@to_string` writes the text [`@dump`](derive.md#dump) prints into a buffer.
`@from_string` reads it again:

```c
#include <cccc/derive.h>

@text                                  // @to_string and @from_string
@destroy
typedef struct {
    int   id;
    char *name @owned;
} Item;

Item   item = {1, "ann"}, copy;
char   buf[64];
size_t need = item.to_string(buf, sizeof buf);
// Item { id = 1, name = "ann" }

long at = Item.from_string(buf, &copy);
if (at)
    printf("mistake at character %ld\n", at);
else
    copy.destroy();
```

| Mark | Gives |
|---|---|
| `@to_string` | `size_t T_to_string(const T *a, char *b, size_t c)` |
| `@from_string` | `long T_from_string(const char *a, T *b)` |
| `@text` | Both |

They are in `<cccc/derive/text.h>`. On an enum the same marks give
[the names of its constants](derive-enum.md). For other programs to read, use
[JSON](derive-json.md).

## Writing

`to_string` works as `snprintf`: it returns the length of the whole text, writes
what fits and always ends it with a zero. `item.to_string(NULL, 0)` only measures.

Members marked `@skip("dump")` are left out of both directions.

## Reading

| Result | Meaning |
|---|---|
| 0 | `*b` is filled in |
| 1 or more | Where reading stopped, counted from 1 |
| -1 | Out of memory |

When reading fails, `*b` keeps what it had and nothing is leaked. What `*b` owned
before is not freed, so pass a struct that owns nothing.

- The members can be in any order, with any white space between them. The name
  before `{` can be left out, and is not checked.
- An unknown member, one that is there twice and one that is missing are
  mistakes. A missing one with a [default](constructors.md#default-values) gets
  that instead, as does a member that is skipped. Without a default, a skipped
  member is zero.
- A number that does not fit its member, or is outside its
  [`@range`](derive-validate.md), is a mistake.
- An enum constant can be its name or its number.
- At most 1000 structs and lists may be inside one another. That takes a few megabytes of
  stack when the struct is large, more than a thread may have.

A struct that owns something needs a `destroy`, from
[`@destroy`](derive-lifecycle.md) or your own, to undo a read that fails.

### Lengths

The length of an `@owned(n)` array comes from the array. If `n` is in the text
too, both have to agree. That also holds for a length that is skipped:

```c
@from_string
@destroy
typedef struct {
    int  n @skip("dump");                 // 3 for "{ v = { 1, 2, 3 } }"
    int *v @owned(n);
} List;
```

## Struct members

A member that is a struct uses the `to_string` and `from_string` of its type, if
it has them. Your own versions look like the generated ones:

```c
typedef struct { int y, m; } Date;

@method(to_string)
size_t date_write(const Date *d, char *b, size_t n) {
    return (size_t)snprintf(b, n, "%d-%d", d->y, d->m);
}

@static_method(Date, from_string)
long date_read(const char *s, Date *d) {
    int y, m;
    if (sscanf(s, "%d-%d", &y, &m) != 2)
        return 1;
    *d = (Date){y, m};
    return 0;
}
```

- `from_string` gets a copy of just its part of the text, up to the next `,` or
  `}` that is not inside braces or quotes. Write text with a comma of its own in
  quotes.
- It leaves `*d` alone when it fails.
- A type that has `to_string` needs `from_string` for this too, and `dump` when
  the outer struct has `@dump`.

## What is refused

These have to be marked `@skip("dump")`:

| Member | `@to_string` | `@from_string` |
|---|---|---|
| Unmarked pointer | Writes the address | Error |
| `@content` | Follows it | Error: nothing would free the copy |
| `@owned @free_with(f)`, `void *`, `FILE *` | Follows it, or an error for `void *` | Error |
| `@owned` with a default other than `NULL` | | Error: `destroy` would free it |
| Two `@owned` arrays with one length | | Error |
| Union, flexible array, `_Atomic`, vector | Error | Error |
