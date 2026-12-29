# new and delete

`<cccc/new.h>` constructs a struct or union on the heap and frees it:

```c
#include <cccc/new.h>

typedef struct {
    float x, y = 0;
} Vec2;

Vec2 *v = new Vec2(3, .y = 4);
if (!v)
    return 1;       // out of memory
v->x = 5;
delete v;
```

| Written | Does |
|---|---|
| `new T(...)` | Allocates and [constructs](constructors.md) a `T`, with its keys, defaults and `@ctor`. Gives a `T *`, or `NULL` |
| `new value` | The same with a copy of any struct or union value: `new Doc.parse(s)`, `new v`, `new *p` |
| `delete p;` | Calls [`destroy`](#destroy) if the type has it, then `free`. Does nothing for `NULL` |

`--plugin=new` includes the header in every input instead. It includes
`<cccc/constructors.h>` and [`<cccc/methods.h>`](methods.md). A longer example is
`examples/constructors/list.c`.

## Destroy

`delete` calls the type's `destroy` method first. Write one, or let
[`@destroy`](derive-lifecycle.md#destroy) free everything marked `@owned`:

```c
#include <cccc/derive.h>
#include <cccc/new.h>

@destroy
typedef struct {
    char *name @owned;
} Person;

Person *p = new Person(strdup("Ada"));
delete p;           // frees p->name, then p
```

Without a `destroy`, `delete` on a struct that has an `@owned` member, or holds
another struct with a `destroy`, is an error: it would leak.

## Rules

- When memory runs out, `new` gives `NULL` and does not evaluate its value, so
  the arguments' side effects do not happen.
- `new v` copies like `=`: both structs then point to the same `@owned` members.
  Use [`clone`](derive-lifecycle.md#clone) for a copy of its own.
- `delete p` leaves `p` as it is. It gives no value.
- The memory comes from `malloc`, or `aligned_alloc` for a type that needs more
  alignment, so `free` and `delete` both fit any such pointer.
- The [borrow checker](borrow.md) knows both: it reports a missing `delete`, a
  second one, and a use after it.

## The names

`new` and `delete` are [words defined as operators](macros-operators.md#words),
not keywords. A variable, function, type or macro of that name hides them where
it is in scope, and members, tags and labels can have those names too:

```c
void replace(Node *old, Node *new) {
    old->next = new;    // the parameter
}
```

## Limitations

- Only structs and unions. `new int(42)` is an error.
- `new Vec2` needs its parentheses: `new Vec2()` when every member has a default.
- No arrays or allocators of your own (#622).
- Not in the body of a comptime function. They work in a `Quote`.
