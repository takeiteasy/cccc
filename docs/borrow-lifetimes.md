# Borrowed Pointers and Their Lifetimes

How the [borrow checker](borrow.md) follows a pointer that a function returned, or one to a local.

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
| No mark | Any pointer argument. Only `@borrowed` code goes by this |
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

The mark is checked where the function is defined: returning a pointer into a parameter that `@from` leaves out is an error.

```c
@borrowed int *@from(a) pick(int *a, int *b) {
    return *a ? a : b;      // error: this may point into 'b', which @from does not name
}
```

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

## Limitations

| Not reported | Why |
|---|---|
| A result that points into a global | The call does not show it |
| A local's address stored in a global or an object, outside `@borrowed` code | It may be set again in time |
| A local's address inside a struct that is copied or returned, `n->view = (struct view){&x};` | Only pointers stored by themselves are followed |
