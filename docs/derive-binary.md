# Binary

`@serialize` writes a struct as bytes, and `@deserialize` reads them:

```c
#include <cccc/derive.h>

@binary                                // @serialize and @deserialize
@destroy
typedef struct {
    char *title @owned;
    int   n;
    int  *words @owned(n);
    int   cache @skip("serialize");
} Doc;

size_t size = doc.serialize(NULL, 0);
void  *buf  = malloc(size);
doc.serialize(buf, size);

Doc  copy;
long at = Doc.deserialize(buf, size, &copy);
if (at)
    printf("mistake at byte %ld\n", at);
else
    copy.destroy();
```

| Mark | Gives |
|---|---|
| `@serialize` | `size_t T_serialize(const T *a, void *b, size_t c)` |
| `@deserialize` | `long T_deserialize(const void *a, size_t b, T *c)` |
| `@binary` | Both |
| `@skip("serialize")` | On a member: left out of both. Reading gives it its [default](constructors.md#default-values), or zero |

They are in `<cccc/derive/binary.h>`. The bytes are the same on every platform
cccc supports. `examples/derive_records.c` keeps several records in one file.

## Writing

`serialize` returns the size of the whole record, and writes nothing past the `c`
bytes at `b`. When the result is larger than `c`, what is there is incomplete.

Pointers need `@owned` or `@content`, as everywhere in
[`<cccc/derive.h>`](derive.md#pointers). What they lead to is written too. A target
that two members share is written twice, and one that leads back to its start never
ends, so mark a back link `@skip`.

## Reading

| Result | Meaning |
|---|---|
| 0 | `*c` is filled in |
| 1 or more | The byte where reading stopped, counted from 1 |
| -1 | Out of memory |

When reading fails, `*c` keeps what it had and nothing is leaked. What `*c` owned
before is not freed, so pass a struct that owns nothing.

- Every length is checked against the bytes that are left before memory is
  allocated, so damaged data is safe to read.
- A number outside the [`@range`](derive-validate.md) of its member is a mistake.
- All `b` bytes have to be used. For several records in a row, store the size of each.
- Other structs may be inside one another up to 1000 deep. Writing has no such
  limit, so a deeper tree can be written but not read. A list linked by one member,
  such as `next`, can have any length.
- A struct that owns something needs a `destroy`, from
  [`@destroy`](derive-lifecycle.md) or your own, to undo a read that fails.

## When the struct changes

A record starts with a fingerprint of the struct. Reading data of another shape stops
at byte 1:

| Change | Old data |
|---|---|
| A member added, removed, moved, renamed or given another type | Refused |
| The same in a struct inside it | Refused |
| Another array length or bit-field width | Refused |
| The struct a pointer leads to moved from below this one to above it, or back | Refused |
| A skipped member | Still read |
| Another `@range` | Still read, if the numbers are in it |
| A constant added to an enum | Still read |
| The constants of an enum in another order | **Still read, with the wrong meaning** |

Use [JSON](derive-json.md) for data that has to outlive such changes.

## The bytes

Numbers are stored with the lowest byte first, and nothing is padded.

| Value | Bytes |
|---|---|
| A record | The fingerprint, 8 bytes, then the members in order |
| Integer, enum, bit-field | As many as its type has. `_BitInt(N)` takes N/8, rounded up |
| `bool` | 1, which is 0 or 1 |
| `float`, `double`, `_Float16`, `_Complex` | Those of the value, NaN included |
| `char` array | A length of 8 bytes, then the text up to a zero |
| Other array | Its elements |
| Pointer | 1, which is 0 for `NULL`, then what it leads to |
| String, `@owned(n)` array | A length of 8 bytes, then the elements |
| `next`, a pointer to the struct's own type | For each node after this one a 1 and its other members, then a 0 |
| Struct | Its members |

What follows a zero in a `char` array is lost. Use `unsigned char` for raw bytes.

## Struct members

A member that is a struct uses the `serialize` and `deserialize` of its type, if it
has them. Its bytes then come after their size. Write your own to choose them:

```c
typedef struct { int y, m; } Date;

@method(serialize)
size_t date_write(const Date *d, void *b, size_t n) {
    short months = (short)(d->y * 12 + d->m);
    if (n >= sizeof months)
        memcpy(b, &months, sizeof months);
    return sizeof months;
}

@static_method(Date, deserialize)
long date_read(const void *b, size_t n, Date *d) {
    short months;
    if (n != sizeof months)
        return 1;
    memcpy(&months, b, sizeof months);
    *d = (Date){months / 12, months % 12};
    return 0;
}
```

`deserialize` leaves `*d` alone when it fails, and the position it returns is turned
into one in the whole record. A type needs both functions for `@binary`. The
fingerprint has only the name of such a type, so check for changes yourself.

## In your own macros

`Serialize` and `Deserialize` build an expression that does the same for a value of
any type, such as an `int`, an array, or a struct from a header you can't mark:

```c
#pragma cccc comptime begin
@comptime Node *SAVE(Node *value, Node *buf, Node *size) {
    return Serialize(GetType("Point"), value, buf, size);
}
@comptime Node *LOAD(Node *buf, Node *size, Node *out) {
    return Deserialize(GetType("Point"), buf, size, out);
}
#pragma cccc comptime end

size_t size = SAVE(point, buf, sizeof buf);
long   at   = LOAD(buf, size, &copy);
```

| Function | Expression |
|---|---|
| `Serialize(type, value, buf, size)` | `size_t`, as `a.serialize(buf, size)`. `value` needs an address, such as a variable or `p->x` |
| `Deserialize(type, buf, size, out)` | `long`, as `T.deserialize(buf, size, out)` |

The bytes are those the marks give. A struct that is marked, or has a `serialize` of
its own, uses that. A struct that holds a list needs `@destroy`; nothing else does.

## What is refused

These have to be marked `@skip("serialize")`:

| Member | `@serialize` | `@deserialize` |
|---|---|---|
| Unmarked pointer | Error | Error |
| `@content` | Follows it | Error: nothing would free the copy |
| `@owned @free_with(f)` | Follows it | Error |
| `void *`, `FILE *` | Error | Error |
| `long double`, which differs between platforms | Error | Error |
| Two `@owned` arrays with one length | | Error |
| Array whose elements have nothing to store | Error | Error |
| Union, flexible array, `_Atomic`, vector, block | Error | Error |
