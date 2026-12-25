# Borrowed Code

Mark a function, block or stretch of a file `@borrowed` to refuse everything the [borrow checker](borrow.md) cannot prove.

```c
#include <cccc/borrow.h>
#include <stdlib.h>

char *@owned make_name(void);

@borrowed int initial(const char *s) {
    return s[0];                // a plain pointer is only borrowed
}
@borrowed int run(int c) {
    char *p = make_name();
    int   r = initial(p);       // fine: 'initial' does not keep it
    if (c)
        free(p);
    return r;                   // error: 'p' may not be freed before this return
}
```

## Marking Code

| Form | Covers |
|---|---|
| `@borrowed` on a function or `{ }` block | The function or the block |
| `#pragma cccc borrowed begin` … `end` | What the file writes between them, declarations included |
| `@unsafe` on a function or block | [Turns the extra rules off](borrow.md#turning-it-off) |

A pragma covers its own file, not the headers it includes.

## What It Means

| | Plain code | `@borrowed` code |
|---|---|---|
| A bug on some paths | Not reported | Error, worded "may be" |
| A plain pointer parameter or result | Says nothing | Only borrowed: not freed, not kept |
| Passing a pointer to a function that says nothing | An owned pointer becomes unknown | [Error](borrow-lifetimes.md#what-a-function-may-keep), unless the parameter is `@noescape` |
| A pointer from `malloc` or marked `@nullable`, used before a null test | Not reported | Error |

A function's declaration counts as `@borrowed` if it is written in a `@borrowed` stretch, so put a header's declarations between the pragmas:

```c
#pragma cccc borrowed begin
int  print_name(const char *name);     // only uses it
void keep_name(char *name @owned);     // takes it
#pragma cccc borrowed end
```

## What It Refuses

| Rule | Example |
|---|---|
| Freeing or handing on a pointer that is not owned | `void f(char *p) { free(p); }` |
| Returning an owned pointer from a function whose result is not `@owned` | `char *f(void) { return make_name(); }` |
| [Keeping a pointer](borrow-lifetimes.md#what-a-function-may-keep) that was only lent | `void f(struct node *n, char *name) { n->name = name; }` |
| Storing an owned pointer where nothing is `@owned` | `n->name = make_name();` |
| Using a pointer that may be null, freed or unset | `p = malloc(8); p[0] = 1;` |
| `p = realloc(p, n)` | If it fails, the old block is lost. Use a second pointer |
| Giving an owned pointer to a libc function that keeps it | `putenv(p);`, `setvbuf(f, p, _IOFBF, 64);`, `freopen(path, "w", f);` |
| Taking the address of an owning pointer, or converting it to an integer | `q = &p;` |
| `asm`, `goto *p` and `setjmp` | The paths cannot be followed |

A loop that grows a buffer passes:

```c
@borrowed char *@owned @nullable grow(char *p @owned, int n) {
    char *q = realloc(p, n);
    if (!q) {
        free(p);        // realloc failed: p is still owned
        return NULL;
    }
    return q;
}
```

## Calls That May Free

`const` says what a call may do. A call may free or move anything that a non-`const` parameter leads to through `@owned` members, so it ends the pointers read from there:

```c
struct vec { int *data @owned; int n; };
void vec_push(struct vec *v @noescape, int x);
int  vec_len(const struct vec *v @noescape);

@borrowed int use(struct vec *v) {
    int *p = v->data;
    int  n = vec_len(v);    // const: p is still good
    vec_push(v, n);
    p[0] = 1;               // error: 'p' may be used after a call that can free it
    p = v->data;            // read it again
    return p[0];
}
```

| Rule | Example |
|---|---|
| Two arguments may not reach the same owner if the call may change it | `append(v, v)`, `grow(v, v->data)` |
| What a `const` parameter leads to may not be freed, or passed on as non-`const` | `void f(const struct vec *v) { free(v->data); }` |
| A struct passed by value counts as non-`const` | `consume(*v)` |
| What a function returned [may point into any pointer argument](borrow-lifetimes.md), unless `@from` says otherwise | `p = vec_at(v, 0); vec_push(v, 1); p[0]` |
| A pointer read from a global that owns it ends at any call, except to a known libc function | `p = app.name; log_line("x"); p[0]` |

A type with no `@owned` members, however deep, has nothing to free: `swap(&a, &a)` on two points is fine. So are different members of one struct, `append(&s.a, &s.b)`, by name or through a pointer to one.

A function that only writes elements, such as `vec_set`, can take a `const struct vec *`: C lets it write through `v->data`, and callers keep their pointers.

## Freeing a Struct

Before a struct is freed, each of its `@owned` members has to be freed, handed on, moved out or null:

```c
struct vec { int *data @owned; int n; };

@borrowed void drop(struct vec *v @owned, int keep) {
    if (!keep)
        free(v->data);
    free(v);                // error: 'v->data' may not be freed before 'v', which owns it
}
@borrowed int *@owned take_data(struct vec *v @owned) {
    int *data = v->data;
    free(v);                // fine: 'data' owns it from here
    return data;
}
```

| Struct | Judged |
|---|---|
| An `@owned` parameter, or an `@owned` result of your own function | Every `@owned` member |
| From `malloc`, or a local | Members that this function has set |
| Given to a call that may change it, such as `vec_clear(v)` | No: the call is trusted |
| Used as an array, `v[i]` or `v++` | No |

## Copies

A struct and its copy own the same memory, so a call that is given one may free what the other holds:

```c
struct vec { int *data @owned; int n; };
void vec_push(struct vec *v @noescape, int x);

@borrowed int stale(struct vec *v) {
    struct vec t = *v;
    vec_push(v, 1);
    return t.data[0];       // error: 't.data' may be used after a call that can free it
}
@borrowed int moved(struct vec *v) {
    struct vec t = *v;
    vec_push(&t, 1);
    *v = t;                 // v has the new data
    return v->data[0];
}
```

To take the data out of a struct, clear the struct with an assignment. The checker cannot see that a function such as `vec_init(v)` only clears it:

```c
struct vec { int *data @owned; int n; };

@borrowed void empty(struct vec *v) {
    struct vec old = *v;
    *v = (struct vec){0};
    free(old.data);
}
```

## Elements

Two [array elements](borrow.md#array-elements) may be the same unless their indexes are known to differ:

```c
struct vec { int *data @owned; int n; };
void vec_push(struct vec *v @noescape, int x);
void append(struct vec *a @noescape, struct vec *b @noescape);

@borrowed int join(struct vec *v, int i, int j) {
    append(&v[0], &v[1]);
    append(&v[i], &v[i + 1]);
    append(&v[i], &v[j]);   // error: arguments 1 and 2 reach the same owner, and this call may change it
    if (i != j)
        append(&v[i], &v[j]);
    int *p = v[i].data;
    vec_push(&v[j], 1);
    return p[0];            // error: 'p' may be used after a call that can free it
}
```

| Tells two indexes apart | Example |
|---|---|
| A constant distance | `v[0]` and `v[1]`, `v[i]` and `v[i + 1]` |
| A test: `!=`, `==`, `<`, `<=`, `>` or `>=` | `if (i == j) continue;`, `while (i < j)`, `if (i > 0)` for `v[0]` and `v[i]` |
| How one is set from the other | `for (j = i + 1; j < n; j++)`, `last = n - 1` |
| A test of two pointers to elements | `a = &v[i]; b = &v[j]; if (a != b)` |

This is known until either index is set to something else, and follows `i++` and `i += 2`:

```c
struct vec { int *data @owned; int n; };
void append(struct vec *a @noescape, struct vec *b @noescape);

@borrowed void join_pairs(struct vec *v, int n) {
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            append(&v[i], &v[j]);
}
```

These say nothing, so code that relies on them needs `@unsafe`:

- a test kept in a variable: `bool other = i != j; if (other) ...`
- an index that is not a local integer, such as `s->n - 1`: copy it to a local first
- two tests combined: `if (i < j && j < k)` says nothing about `i` and `k`
- a distance that a loop varies, such as `i` catching up with a `j` that started at 20

A pointer that moves, as in `for (e = v; e < end; e++)`, counts as pointing at all of `v` ([#487](https://github.com/takeiteasy/cccc/issues/487)).

## What It Does Not Prove

`@borrowed` code that compiles is not guaranteed free of memory errors. Rust and [safe-c](https://github.com/safe-c-project/safe-c) refuse every construct they have no rule for; this checker does not.

| Gap | Rust | safe-c |
|---|---|---|
| Two files that declare one function differently | Caught | Caught when linking |
| Two structs that own the same memory for the caller, after `*a = *b` | Caught | Caught |
| A copy put back after a call that may have freed what it holds: `saved = *s; parse(s); *s = saved;`. Using `s->data` in the same function is an error | Caught | Caught |
| An element read after a loop freed it: `for (...) free(v[i].data); v[0].data[0]` | Caught | Partly |
| Pointers kept in unions | Needs `unsafe` | Refused, or needs `__unsafe` |
| What a struct still owns after a call that may change it, as in `vec_push(&v, 1);` and no free ([#490](https://github.com/takeiteasy/cccc/issues/490)) | Caught | Caught |
| Data races | Caught | Caught with its lock annotations |

Indexes and lengths are the job of [checked pointers](checked-pointers.md), and races of [`-fthread-safety`](threading.md#race-and-deadlock-checks).
