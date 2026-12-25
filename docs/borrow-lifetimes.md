# Borrowed Pointers and Their Lifetimes

How the [borrow checker](borrow.md) follows a pointer that a function returned, one to a local, and one that a function was lent.

```c
#include <cccc/borrow.h>
#include <stdlib.h>
#include <string.h>

int after_equals(const char *text) {
    char *s = strdup(text);
    if (!s)
        return 0;
    char *p = strchr(s, '=');
    free(s);
    return p ? p[1] : 0;    // error: 'p' is used after it was freed
}
```

## What a Call Returns

`@from` on a result names the parameters it points into:

```c
struct vec { int *data @owned; int n; };
void vec_drop(struct vec *v @owned);
int *@from(v) vec_at(struct vec *v, int i);

int first(struct vec *v @owned) {
    int *p = vec_at(v, 0);
    vec_drop(v);
    return p[0];            // error: 'p' is used after it was handed on
}
```

| Result | Points into |
|---|---|
| `int *@from(v) f(...)` | `v`, or something it owns |
| `int *@from(a, b) f(...)` | Either of them |
| `const char *@from() f(...)` | None of the arguments, such as a string literal or memory from an arena |
| No mark | Any pointer argument [whose type allows it](#limitations). Only `@borrowed` code goes by this |
| `@owned` | Nothing: it is the caller's |
| `strchr`, `strstr`, `memchr`, `bsearch`, `strtok` and other libc functions | The argument they search |

`free(v)` frees only `v` itself, and `p` may point to something `v` owns. So plain code reports a use after `free(v)` only for the libc functions above.

## In `@borrowed` Code

A result ends when a call [may change what it points into](borrow-strict.md#calls-that-may-free), with or without a mark:

```c
struct vec { int *data @owned; int n; };
#pragma cccc borrowed begin
void        vec_push(struct vec *v, int x);
int        *vec_at(struct vec *v, int i);
const char *@from() vec_kind(struct vec *v);

int use(struct vec *v) {
    const char *kind = vec_kind(v);
    int        *p    = vec_at(v, 0);
    vec_push(v, 1);
    if (kind[0] == 'e')     // fine: it does not point into v
        return 0;
    return p[0];            // error: 'p' may be used after a call that can free it
}
#pragma cccc borrowed end
```

| Tip | Why |
|---|---|
| Declare accessors with a `const` parameter, `vec_at(const struct vec *v, int i)` | Otherwise the next `vec_at` ends the pointer from the last one |
| Mark functions that allocate from an arena `@from()` | Otherwise each `node_new(arena)` ends the nodes before it |
| Mark lookups with what they search, `struct node *@from(l) find(struct list *l, const char *key)` | Otherwise the result may point into `key`, and storing it in `l` keeps `key` |

The mark is checked where the function is defined: returning a pointer into a parameter that `@from` leaves out is an error.

```c
@borrowed int *@from(a) pick(int *a, int *b) {
    return *a ? a : b;      // error: this may point into 'b', which @from does not name
}
```

### Structs

A pointer inside a struct that a call returned follows the same rules. `@from` goes on the function, before or after it, because there is no `*` to write it after:

```c
struct vec  { int *data @owned; int n; };
struct view { int *p; int n; };
#pragma cccc borrowed begin
void vec_push(struct vec *v, int x);
@from(v) struct view vec_view(struct vec *v, struct vec *log);

int sum(struct vec *v, struct vec *log) {
    struct view w = vec_view(v, log);
    vec_push(log, 1);       // fine: w does not point into log
    vec_push(v, 1);
    return w.p[0];          // error: 'w.p' may be used after a call that can free it
}
#pragma cccc borrowed end
```

An `@owned` member of the struct belongs to the caller, and points into none of the arguments.

## Pointers to Locals

A local's memory ends with its scope. Returning its address, or using it later, is an error everywhere:

```c
int *counter(void) {
    int n = 1;
    return &n;              // error: this returns the address of 'n', which ends here
}
int last(int n) {
    int *p = NULL;
    for (int i = 0; i < n; i++) {
        int x = i;
        p = &x;
    }
    return p ? *p : 0;      // error: 'p' points to 'x', whose scope has ended
}
```

Arrays, parameters, compound literals and `alloca` count as locals. A `static` local does not end.

In `@borrowed` code, a local's address may be stored outside the function only until the local ends. Put the old value back on every path:

```c
struct vm { int *jump; };

@borrowed int run(struct vm *vm, int fail) {
    int here = 0, *old = vm->jump;
    vm->jump = &here;       // error: this keeps the address of 'here', whose scope ends before it is set again
    if (fail)
        return 1;           // this path forgets to
    vm->jump = old;
    return 0;
}
```

## What a Function May Keep

In `@borrowed` code a plain pointer parameter is only lent. Storing it where it outlives the call is an error, and so is passing it, or a local's address, to a function that does not say what it does with it:

```c
struct item { const char *name; };
int measure(const char *s);

@borrowed int set(struct item *it, const char *name) {
    it->name = name;        // error: this keeps 'name' after the call, which only borrows it
    return measure(name);   // error: nothing says whether this call keeps 'name'; declare it in @borrowed code, or the parameter @noescape or @owned
}
```

`@noescape` on a parameter says that the call does not keep it. Where the function is defined, storing it is an error in plain code too; passing it on is checked only in `@borrowed` code. It also works in the type of a callback:

```c
int measure(const char *s @noescape);

@borrowed int both(const char *s, int (*use)(const char *s @noescape)) {
    return measure(s) + use(s);
}
```

| Case | Allowed in `@borrowed` code |
|---|---|
| Storing it in a local, or in an object freed before the function returns | Yes |
| Storing it and putting the old value back on every path | Yes |
| Storing a pointer from an object back into the same object, `l->head = l->head->next` | Yes |
| Keeping it on purpose, `parser->text = text` | With `@unsafe`, or as an `@owned` parameter ([#489](https://github.com/takeiteasy/cccc/issues/489)) |
| Storing it in an out-parameter, `*rest = text + 1` | With `@unsafe`; or return it |
| Swapping two borrowed pointers, `*a = *b` | With `@unsafe` |
| Copying or swapping two borrowed structs, `*a = *b` | Yes |
| Storing it inside a struct, `*it = (struct item){.name = name}` | As when it is stored by itself |

libc functions need no marks.

## Pools

An allocator marked `@from(pool)` ties its blocks to the pool, so using one
after the pool is freed is an error in plain code too:

```c
struct pool;
struct pool *@owned pool_new(void);
void pool_free(struct pool *p @owned);
void *@from(p) pool_alloc(struct pool *p, size_t size);

int use(void) {
    struct pool *p = pool_new();
    int         *a = pool_alloc(p, sizeof *a);
    pool_free(p);
    return *a;             // error: 'a' is used after it was handed on
}
```

Two things about pools cannot be said:

- **A function that ends every block but keeps the pool**, such as
  `pool_reset(p)`. A block used after it is not reported when `struct pool` is
  only declared.
- **An allocator that keeps earlier blocks.** When `struct pool` is defined and
  has `@owned` members, `@borrowed` code takes a second `pool_alloc(p, n)` as
  able to free the first block. Declare the struct without defining it there, or
  use `@unsafe`.

## Limitations

| Not reported | Why |
|---|---|
| A result that points into a global | The call does not show it |
| An unmarked result that points into an argument of an unrelated type, such as a `struct a *` into a local `struct b` | The types say it points elsewhere. `char` and `void` pointers count as any type, and `@from` always counts |
| A local's address stored in a global or an object, outside `@borrowed` code | It may be set again in time |
| A lent pointer inside a struct that is passed by value | The struct's members are not looked at when it is passed |
| `@from` on a struct result, when two declarations name different parameters | The first one counts |
| `@from` on a struct result, in a call through a function pointer | The mark is not part of the pointer's type. The result may point into every argument |
| A pointer put in a struct and read back after a call that got the struct, `t.name = b->data; use(&t); refill(b); t.name[0]` | The call may have changed it |
