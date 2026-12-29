# Generating functions from a struct

`<cccc/derive.h>` writes the functions you would otherwise write member by
member. Mark the struct with what you want:

```c
#include <cccc/derive.h>
#include <stdio.h>

@equals
@hash
@dump
typedef struct {
    int         id;
    const char *name @content;         // the string counts, not its address
    int         cache @skip("equals", "dump");
} Item;

Item a = {1, "ann", 7}, b = {1, "ann", 8};
a == b;                                // true
a.hash() == b.hash();                  // true
a.dump(stdout);                        // Item { id = 1, name = "ann" }
```

| Mark | Gives | Header | Page |
|---|---|---|---|
| `@equals` | `a == b`, `a != b`, `T_equals(&a, &b)` | `<cccc/derive/equality.h>` | [derive-equality.md](derive-equality.md) |
| `@hash` | `a.hash()`, `T_hash(&a)` | the same | [derive-equality.md](derive-equality.md) |
| `@hashable` | `@equals` and `@hash` | the same | |
| `@compare` | `a < b`, `a <=> b` and the rest, `T_compare(&a, &b)` | `<cccc/derive/compare.h>` | [derive-compare.md](derive-compare.md) |
| `@ordered` | `@equals` and `@compare` | the same | |
| `@dump` | `a.dump(file)`, `T_dump(&a, file)` | `<cccc/derive/dump.h>` | [below](#dump) |
| `@clone`, `@destroy` | `a.clone(&b)`, `a.destroy()` | `<cccc/derive/lifecycle.h>` | [derive-lifecycle.md](derive-lifecycle.md) |
| `@lifecycle` | `@clone` and `@destroy` | the same | |
| `@to_string`, `@from_string` | `a.to_string(buf, size)`, `T.from_string(s, &a)` | `<cccc/derive/text.h>` | [derive-text.md](derive-text.md) |
| the same on an enum | `E_to_string(e)`, `E_from_string(s, &e)` | the same | [derive-enum.md](derive-enum.md) |
| `@text` | `@to_string` and `@from_string` | the same | |
| `@to_json`, `@from_json` | `a.to_json(buf, size)`, `T.from_json(s, &a)` | `<cccc/derive/json.h>` | [derive-json.md](derive-json.md) |
| `@json` | `@to_json` and `@from_json` | the same | |
| `@serialize`, `@deserialize` | `a.serialize(buf, size)`, `T.deserialize(buf, size, &a)` | `<cccc/derive/binary.h>` | [derive-binary.md](derive-binary.md) |
| `@binary` | `@serialize` and `@deserialize` | the same | |
| `@getters`, `@setters` | `a.get_x()`, `a.set_x(b)` | `<cccc/derive/accessors.h>` | [derive-accessors.md](derive-accessors.md) |
| `@accessors` | `@getters` and `@setters` | the same | |
| `@bitflags`, on an enum | `E_set(a, b)`, `E_has(a, b)`, `E_format(a, buf, size)` | `<cccc/derive/flags.h>` | [derive-flags.md](derive-flags.md) |
| `@validate`, `@clamp` | `a.validate()`, `a.clamp()`, for members with `@range` | `<cccc/derive/validate.h>` | [derive-validate.md](derive-validate.md) |

`<cccc/derive.h>` includes all of them; a header of its own compiles
faster. `--plugin=derive` includes `<cccc/derive.h>` in every input instead. A
longer example is `examples/derive_tasks.c`; `examples/derive_notes.c` copies and
frees a list, `examples/derive_settings.c` loads and saves JSON,
`examples/derive_records.c` a file of binary records, and
`examples/derive_config.c` a checked configuration.

- The struct is defined at file scope, and has a tag or a typedef that names it.
- The functions are weak[^weak], so a marked struct can sit in a header that
  several files include.
- The method calls need no other header. Pass `T_equals`, `T_hash` or
  `T_compare` where a function pointer is wanted.

## Pointers

An unmarked pointer member stands for its address. Two structs whose `name`
strings are equal but separate are then different. Say what it points to:

| Member | Its value |
|---|---|
| `char *p;` | The address |
| `char *p @content;` | A string |
| `int *p @content;` | One `int` |
| `int *p @content(n);` | `n` of them, where `n` is an integer member |
| `char *p @content(n);` | `n` bytes, zeros included |
| `@owned` for `@content` | The same, and the struct [frees it](derive-lifecycle.md) |

`@count(n)` on a [checked pointer](checked-pointers-arrays.md) gives the length
too: `int *v @owned @array @count(n);`.

The elements of an array, or what a pointer leads to, can be marked as well:

| Member | Its value |
|---|---|
| `char *@owned *names @owned(n);` | `n` strings |
| `const char *@content rows[4];` | 4 strings |
| `char **names @owned(n);` | `n` addresses |

`NULL` is a value of its own, equal only to `NULL`. Two members that hold the
same pointer are equal without a look at what it points to. A negative length is no
elements.

A pointer can lead to a struct of the same type, such as `next` in a list. The
generated function then calls itself for each node, so a very long list needs as
much stack.

The struct a member points to can be defined later in the file. It needs the
mark itself, and a tag that is the same as its typedef:

```c
typedef struct Owner Owner;

@equals
typedef struct {
    int    id;
    Owner *owner @content;
} Pet;

@equals
struct Owner {
    char name[16];
};
```

## Struct members

A member that is itself a struct uses its type's own function, written by hand
or generated: `==` for `@equals`, `<=>` for `@compare`, a method `hash` for
`@hash`, a method `dump` for `@dump`, and [`clone` and
`destroy`](derive-lifecycle.md#struct-members), and those for
[text](derive-text.md#struct-members), [JSON](derive-json.md#struct-members) and
[binary](derive-binary.md#struct-members).
Without one, its members are
taken one by one, so an inner struct needs no mark.

```c
typedef struct {
    double value;
} Rough;

@operator("==")
bool rough_equals(Rough a, Rough b) { return fabs(a.value - b.value) < 0.01; }

@equals
typedef struct {
    int   id;
    Rough weight;                      // compared with rough_equals
} Sample;
```

Declare that function before the outer struct; a prototype is enough. One that
comes too late is an error.

## Leaving members out

`@skip` on a member leaves it out of everything, and `@skip("json", "equals")` out
of what it names:

```c
typedef struct Node {
    int          id;
    struct Node *prev @skip;           // a back link
    int          hits @skip("equals", "json");
} Node;
```

| Name | The member is left out of |
|---|---|
| `"equals"` | `==`, the hash and the order |
| `"dump"` | `@dump`, and the [text](derive-text.md) |
| `"json"` | [`@to_json` and `@from_json`](derive-json.md) |
| `"serialize"` | [`@serialize` and `@deserialize`](derive-binary.md) |
| `"accessors"` | [`@getters` and `@setters`](derive-accessors.md) |
| `"validate"` | [`@validate` and `@clamp`](derive-validate.md) |
| `"clone"` | [A copy](derive-lifecycle.md#members-that-need-more-than-free), where it is zero |

`@destroy` frees a skipped `@owned` member all the same. A struct that is read gets
the member's [default](constructors.md#default-values), or zero.

These members have to be left out, except for `@clone` and
`@destroy`, which have [rules of their own](derive-lifecycle.md#what-is-refused):

| Member | Why |
|---|---|
| A union | Nothing says which member is set |
| A flexible array, `int v[];` | It has no length |
| `_Atomic` | Another thread may change it meanwhile |
| A vector | |
| A block, a `_Complex` or an unmarked pointer, for `@compare` | It has no order |

An anonymous union is fine when each of its members is left out.

## Dump

`@dump` prints one line without a newline:

```text
Item { id = 1, color = GREEN, name = "ann", scores = { 1, 2 }, next = NULL }
```

| Member | Printed as |
|---|---|
| `char` array, string | `"ann"`, with C escapes |
| `bool` | `true` or `false` |
| Enum | The name of the constant, or the number if none has the value |
| `float`, `double` | The fewest digits that read back as the same value |
| Unmarked pointer | The address, or `NULL` |
| `signed char`, `unsigned char` | A number; their arrays are lists |

[^weak]: As for [methods](methods.md), a weak function is not inlined by the
    host compiler.
