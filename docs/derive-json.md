# JSON

`@to_json` writes a struct as JSON, and `@from_json` reads it:

```c
#include <cccc/derive.h>

typedef enum { DRAFT, FINAL } State;

@json                                  // @to_json and @from_json
@destroy
typedef struct {
    char *title @owned;
    State state;
    int   n;
    int  *words @owned(n);
    int   id @json_name("doc_id");
    int   cache @skip("json");
} Doc;

char   buf[256];
size_t need = doc.to_json(buf, sizeof buf);
// {"title":"notes","state":"FINAL","n":2,"words":[3,4],"doc_id":7}

Doc  copy;
long at = Doc.from_json(buf, &copy);
if (at)
    printf("mistake at character %ld\n", at);
else
    copy.destroy();
```

| Mark | Gives |
|---|---|
| `@to_json` | `size_t T_to_json(const T *a, char *b, size_t c)` |
| `@from_json` | `long T_from_json(const char *a, T *b)` |
| `@json` | Both |
| `@json_name("key")` | On a member: its key, instead of its name |
| `@skip("json")` | On a member: left out of both |

They are in `<cccc/derive/json.h>`. `examples/derive_settings.c` loads and saves a
settings file, and turns a position into a line and column.

## Writing

`to_json` works as `snprintf`: it returns the length of the whole text, writes
what fits and always ends it with a zero. `doc.to_json(NULL, 0)` only measures.
There is no white space in the text.

| Member | JSON |
|---|---|
| Integer, `bool` | `7`, `true` |
| `float`, `double` | The fewest digits that read back as the same value. NaN and infinities are `null` |
| Enum | The name of the constant, or the number if none has the value |
| `char` array, string | A string. Bytes above 127 are written as they are, so the text is valid JSON only if they are UTF-8 |
| `char *p @owned(n)` | A string of `n` bytes, zeros included |
| Array, `@owned(n)` | `[1,2]` |
| Struct, pointer to one | `{...}` |
| `NULL` | `null` |

Pointers need `@owned` or `@content`, as everywhere in
[`<cccc/derive.h>`](derive.md#pointers).

## Reading

| Result | Meaning |
|---|---|
| 0 | `*b` is filled in |
| 1 or more | Where reading stopped, counted from 1 |
| -1 | Out of memory |

When reading fails, `*b` keeps what it had and nothing is leaked. What `*b` owned
before is not freed, so pass a struct that owns nothing.

- Keys can be in any order. Unknown keys are ignored.
- A missing key is a mistake, found at the closing `}`, unless the member has a
  default. A key that is there twice is one too.
- A number that does not fit its member is a mistake, such as `300` for an
  `unsigned char` or `1.5` for an `int`. So is one outside the member's
  [`@range`](derive-validate.md). `null` is NaN for a `float` or `double`.
- An enum constant can be its name or its number.
- A string that does not fit its `char` array is a mistake, as is `\u0000` in one
  without a length.
- At most 1000 objects and arrays may be inside one another. That takes a few megabytes of
  stack when the struct is large, more than a thread may have.

A struct that owns something needs a `destroy`, from
[`@destroy`](derive-lifecycle.md) or your own, to undo a read that fails.

### Optional members

Give a member a [default](constructors.md#default-values), and it may be missing:

```c
#include <cccc/constructors.h>

@json
typedef struct {
    int  port = 8080;
    bool verbose = false;
    int  hits @skip("json") = -1;         // always -1 after reading
} Options;

Options options;
Options.from_json("{\"port\": 90}", &options);     // verbose is false
```

A skipped member without a default is zero.

### Lengths

The length of an `@owned(n)` array comes from the array, so `n` can be missing or
marked `@skip("json")`. If it is there, it has to agree.

## Struct members

A member that is a struct uses the `to_json` and `from_json` of its type, if it
has them. Write your own to choose the form:

```c
typedef struct { int y, m; } Date;

@method(to_json)
size_t date_write(const Date *d, char *b, size_t n) {
    return (size_t)snprintf(b, n, "\"%d-%d\"", d->y, d->m);
}

@static_method(Date, from_json)
long date_read(const char *s, Date *d) {
    int y, m;
    if (sscanf(s, "\"%d-%d\"", &y, &m) != 2)
        return 1;
    *d = (Date){y, m};
    return 0;
}
```

`from_json` gets a copy of just its value. It leaves `*d` alone when it fails, and
the position it returns is turned into one in the whole text. A type needs both
functions for `@json`.

## What is refused

These have to be marked `@skip("json")`:

| Member | `@to_json` | `@from_json` |
|---|---|---|
| Unmarked pointer | Error | Error |
| `@content` | Follows it | Error: nothing would free the copy |
| `@owned @free_with(f)` | Follows it | Error |
| `void *`, `FILE *` | Error | Error |
| `@owned` with a default other than `NULL` | | Error: `destroy` would free it |
| Two `@owned` arrays with one length | | Error |
| Union, flexible array, `_Atomic`, vector | Error | Error |
| `_Complex`, integers over 64 bits | Error | Error |

Two members with the same key are an error too.
