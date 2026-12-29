# Copying and freeing structs

`@clone` and `@destroy` write the functions that copy a struct with everything
it owns, and free it again. Mark what it owns with `@owned`:

```c
#include <cccc/derive.h>
#include <stdlib.h>

@lifecycle                              // @clone and @destroy
typedef struct {
    char        *title @owned;
    int          n;
    char *@owned *tags @owned(n);       // n strings, each owned too
    const char  *author;                // not owned: the copy shares it
} Doc;

Doc copy;
if (doc.clone(&copy))                   // or Doc_clone(&doc, &copy)
    return 1;                           // out of memory
copy.destroy();                         // or Doc_destroy(&copy)
```

[derive.md](derive.md#pointers) lists the ways to mark a pointer.

| Mark | Gives |
|---|---|
| `@clone` | `int T_clone(const T *a, T *b)`, 0 on success. Needs a `destroy` |
| `@destroy` | `void T_destroy(T *a)` |
| `@lifecycle` | Both |

## Destroy

`destroy` frees what each `@owned` member leads to and sets the member to
`NULL`, so a second call does nothing. It does not free the struct itself:

```c
Doc *doc = make_doc();
doc->destroy();
free(doc);
```

[`delete doc`](new.md) does both.

To run it at the end of a scope, use [`cleanup`](attributes-cleanup.md):

```c
[[gnu::cleanup(Doc_destroy)]] Doc doc = read_doc();
```

## Clone

`clone` copies all members, then gives the copy its own memory for each
`@owned` one.

- When memory runs out it frees what it had copied, returns 1 and leaves the
  target as it was.
- It does not look at what the target held before. Call `destroy` on a target
  that owns something first. For the same reason `doc.clone(&doc)` leaks.
- `NULL` stays `NULL`. An array of length 0 stays an array, not `NULL`.
- A pointer without `@owned` is copied as it is. One that leads into the struct
  itself, such as `prev` or `tail` in a list, still leads into the original.

## Members that need more than free

Name the function that frees a member with `@free_with`. It takes the pointer
and replaces everything `destroy` would do for that member:

```c
@lifecycle
typedef struct {
    @skip("clone")
    FILE *log @owned @free_with(fclose);
    int   id;
} Job;
```

Nothing says how to copy such a member, so `@clone` wants it marked
`@skip("clone")`, which leaves it zero in the copy. `@skip("clone")` works on any
member. A `FILE *` or `DIR *` that is `@owned` without `@free_with` is an error.

## Struct members

A member that is a struct uses the methods `clone` and `destroy` of its type,
generated or your own. Without them its members are taken one by one, so an
inner struct needs no mark. Your own are marked as [methods](methods.md) and come
before the outer struct:

```c
@method(destroy) void handle_close(Handle *h);
@method(clone)   int  handle_copy(const Handle *h, Handle *out);

@lifecycle
typedef struct {
    Handle in, out;
} Pipe;
```

Your `destroy` has to accept a struct that is all zeros: a `clone` that fails
half way calls it on members it had not reached.

## Lists and trees

A struct can own pointers to its own type. `clone` and `destroy` follow one of
them in a loop, so a list can be of any length:

```c
@lifecycle
typedef struct Node {
    int          value;
    struct Node *next @owned;
} Node;
```

A struct with several such members, as in a tree, takes as much stack as it is
deep along the others. Two structs
that own each other call each other for every step.

## What is refused

| Member | `@destroy` | `@clone` |
|---|---|---|
| `void *p @owned` | Freed | Error: its size is not known |
| A union that owns something | Error | Error |
| `int v[];`, or a struct that ends in one | Left alone | Error, unless `@skip("clone")` |
| `_Atomic` pointer that is `@owned` | Error | Error |
| A type with only one of `clone` and `destroy` | | Error |
| The length of an array marked `@skip("clone")` | | Error, unless the array is too |

Give a union a type of its own with both methods.

`@clone` without `@destroy` calls a `destroy` of yours. Name the function
`Doc_destroy`, or declare it as a method before the struct is defined:

```c
typedef struct Doc Doc;
@method(destroy) void close_doc(Doc *doc);

@clone
struct Doc { char *title @owned; };
```

Without either, linking fails with "undefined function: Doc_destroy".
