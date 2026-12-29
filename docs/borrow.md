# Borrow Checker

Find use after free, double free and leaks while compiling, on every path, with nothing added to the program.

```c
#include <cccc/borrow.h>
#include <stdlib.h>

int first(int n) {
    int *p = malloc(n * sizeof *p);
    if (!p)
        return -1;
    if (n > 5)
        return 0;       // error: 'p' is not freed before this return
    free(p);
    return p[0];        // error: 'p' is used after it was freed
}
```

Each error says where the memory was allocated or freed. Code with no annotations is checked too, and only certain bugs are reported in it. [`@borrowed` code](borrow-strict.md) has stricter rules: what cannot be proven is an error.

## Turning It On

| Way | Use |
|---|---|
| `#include <cccc/borrow.h>` | In the files to check |
| `--plugin=borrow` | Includes it in every input, without editing them |
| `--plugin-opt=borrow=warn` | Reports warnings instead of errors |

Once one input includes the header, every input given in the same command is checked. It works alone or with [checked pointers](checked-pointers.md), which cover bounds, and the order of the two includes does not matter. The program is the same with and without it, in the VM and in a native build.

## What It Reports

| Bug | Example |
|---|---|
| Use after free, through a copy of the pointer too | `q = p; free(p); q[0];` |
| Freeing twice | `free(p); free(p);` |
| A leak at a `return` or at the end of a scope | `if (bad) return 1;` before `free(p)` |
| Losing the only pointer | `p = malloc(4); p = malloc(8);` |
| Dropping a result | `strdup("x");` |
| Use of a pointer that is null | `if (!p) return *p;` |
| Use of a pointer that was never set | `int *p; return *p;` |
| Use of a local's address after its scope ended, or returning it | `int x; return &x;` |
| Use of the old pointer after a `realloc` that worked | `q = realloc(p, 8); if (q) p[0];` |

A bug is certain when every path that reaches the line has it. Each `return` is judged by itself, so a leak on one early return is reported even if the others are fine.

## Saying Who Frees It

libc functions such as `malloc`, `strdup`, `fopen`, `getline` and `free` are known, and so are [`new` and `delete`](new.md). For your own, write the marks after the `*`:

```c
char *@owned           make_name(void);          // the caller has to free it
char *@owned @nullable find_name(void);          // ... and it may be null
void                   take(char *p @owned);     // frees p, or keeps it
int                    fetch(char *@owned *out); // stores a pointer to free
struct person { char *name @owned; };            // the struct has to free it
```

| Mark | On | Meaning |
|---|---|---|
| `@owned` | A result | The caller owns it |
| | A parameter | The call takes it: the caller's pointer is not to be used again |
| | The target of a pointer parameter | The call stores an owned pointer there |
| | A member or local | What is stored there is owned by it |
| `@owned(n)` | A member | The same for an array, whose length is the member `n` |
| `@content`, `@content(n)` | A member | What it points to is part of the value, but not owned. The borrow checker ignores it |
| `@nullable` | Any of these | May be null |
| `@noescape` | A parameter | The call [does not keep it](borrow-lifetimes.md#what-a-function-may-keep) |
| `@from(v)` | A result, or a function that returns a struct | It [points into the argument `v`](borrow-lifetimes.md), or something `v` owns |

```c
void rename(struct person *who) {
    char *name = make_name();
    take(name);
    who->name = name;      // error: 'name' is used after it was handed on
}
```

## What a Struct Owns

`free(t)` frees only `t` itself, so what its `@owned` members hold has to be freed first:

```c
struct pair { char *a @owned; char *b @owned; };

struct pair *new_pair(void) {
    struct pair *t = calloc(1, sizeof *t);
    if (!t)
        return NULL;
    t->a = strdup("a");
    t->b = strdup("b");
    if (!t->b) {
        free(t);           // error: 't->a' is not freed before 't', which owns it
        return NULL;
    }
    return t;
}
```

A function that takes the struct as `@owned` frees the members too, so they are not to be freed before:

```c
struct vec { int *data @owned; int n; };
void vec_drop(struct vec *v @owned);

void drop(struct vec *v @owned) {
    free(v->data);         // v->data = NULL; after this makes it right
    vec_drop(v);           // error: 'v->data' was freed, but is handed on with 'v'
}
```

| Reported | Example |
|---|---|
| Freeing a struct while a member holds what this function stored there | `t->a = strdup("a"); free(t);` |
| The same at the end of a local struct's scope | `struct vec v = {malloc(4), 1};` |
| Setting such a member again | `v->data = malloc(4); v->data = malloc(8);` |
| Handing on a struct after freeing a member, or handing on two copies of it | `t = *v; vec_drop(&t); vec_drop(v);` |

[`@destroy`](derive-lifecycle.md) writes the function that frees all `@owned` members, and `@clone` one that copies them.

What a member held before the function got the struct is [only judged in `@borrowed` code](borrow-strict.md#freeing-a-struct). Members without `@owned` are never reported.

## Pointers into an Object

A pointer read out of a struct is tied to the struct that owns it. It is not to be used once that memory is freed, by name or with its owner:

```c
struct vec { int *data @owned; int n; };
void vec_drop(struct vec *v @owned);

int last(struct vec *v @owned) {
    int *p = v->data;
    vec_drop(v);           // takes v, and the data with it
    return p[0];           // error: 'p' is used after it was handed on
}
```

`free(v)` frees only `v` itself, so it leaves pointers read from `v->data` alone. A call such as `vec_push(v, 1)` might move the data: only `@borrowed` code [reports a use after it](borrow-strict.md#calls-that-may-free).

A pointer that a function returned can be tied to an argument too: see [Borrowed Pointers and Their Lifetimes](borrow-lifetimes.md).

## Array Elements

`v[i]` is followed while `i` stays the same:

```c
void drop(char **names, int i) {
    free(names[i]);
    free(names[i]);        // error: 'names[i]' is freed twice
    i++;
    free(names[i]);        // another element
}
```

| Index | Followed |
|---|---|
| A constant, or a local integer plus or minus a constant: `v[0]`, `v[i]`, `v[i + 1]` | Until the variable changes |
| Anything else: a global, `v[f()]`, `v[--n]`, or a variable whose address is taken | No |

Once the index changes, the checker forgets which element was freed, so a loop such as `for (i = 0; i < n; i++) free(v[i].data);` is fine. A pointer read from an element before stays tied to it.

Storing to one element leaves what is known of another alone, if [their indexes differ](borrow-strict.md#elements):

```c
void replace_next(char **names, int i) {
    free(names[i]);
    names[i + 1] = 0;
    free(names[i]);        // error: 'names[i]' is freed twice
}
```

## Copies of a Struct

A copy of a struct holds the same pointers, so freeing one is freeing the other:

```c
struct vec { int *data @owned; int n; };

void drop_both(struct vec *v) {
    struct vec t = *v;
    free(t.data);
    free(v->data);         // error: 'v->data' is freed twice
}
```

| Copy | Followed |
|---|---|
| `t = *v`, `t = v[i]`, `t = c ? *a : *b`, `(struct vec){p, 1}`, a member that is a struct | Yes |
| `memcpy(&t, v, sizeof t)` between the same struct type | Yes |
| `t.data = v->data` | Yes |
| An array of pointers inside the struct | No |
| A struct that a function returned | [Like a pointer it returned](borrow-lifetimes.md#structs) |

`t = (struct vec){0}` makes every pointer in `t` null. Making a copy never counts as using the pointers in it.

A local struct keeps what is known about it across calls, unless a call is given its address.

## Pointers It Stops Following

In code outside `@borrowed`, these make a pointer unknown, and nothing more is reported about it:

| Case | Example |
|---|---|
| It is passed to a function that does not say what it does with it | `store(p);` |
| It is stored in a global, an array, or a struct that is not a local | `list->head = p;` |
| Its address is taken, or a block or nested function uses it | `&p` |
| It is converted to an integer | `(uintptr_t)p` |

## Turning It Off

`@unsafe` marks code whose rules cannot be proven, such as an allocator or an intrusive list. [Checked regions](checked-pointers-regions.md) read the same mark.

| Form | Effect |
|---|---|
| `@unsafe { ... }` | Errors that need a proof are lifted, in `@borrowed` and `@checked` code. A certain bug is still an error, and run-time bounds checks stay |
| `@unsafe` on a function | Its body is not checked for ownership. Its callers go by its declaration |

## With checked pointers

Both libraries work in one file, in either include order. A bounds cast such as
`dynamic_count(p, 2)` or `assume_count(p, 2)` is still the same pointer:

```c
int *q = assume_count(p, 2);
free(p);
return q[0];               // error: 'q' is used after it was freed
```

[`<cccc/safec.h>`](safec.md) includes both and adds safe-c's marks.

## Limitations

| Not reported | Why |
|---|---|
| A leak in `main`, or before `exit` | The program is ending |
| A leak where the path that allocated has joined one that did not, as after `if (p) puts(p);` | The joined paths are not told apart. `@borrowed` code reports it |
| Overwriting an `@owned` member of a struct the function was given, `who->name = NULL` | It may have been freed or moved before |
| What a struct still owns after a call that may change it, `vec_push(&v, 1)` | The call may have freed it ([#490](https://github.com/takeiteasy/cccc/issues/490)) |
| What the elements of an array own, `v[0].data = malloc(4); free(v);` | Only the array itself is judged |
| Returning a struct after freeing a member, `free(v->data); return v;` | Members are not looked at there |
| The old members of a cleared struct, `old = *v; *v = (struct vec){0};` with `old.data` never freed | It may still be in use elsewhere |
| `@owned` members of a struct that a function returned by value | Nothing says that they were set |
| An element read after a loop freed it, `for (...) free(v[i].data); v[0].data[0]` | Once `i` changes, nothing says which element was freed |
| Freeing `v[i]` twice with a store to `v[j]` in between, or both after `v[i].data = v[j].data`, when nothing relates `i` and `j` | They may be the same element, so storing to one makes the other unknown |
| The same with a whole struct stored in between, `v[1] = (struct vec){0};` | It makes all elements unknown |
| Freeing the same element twice through a moving pointer, `free(*p); p++; p--; free(*p);` | Moving the pointer counts as another element ([#487](https://github.com/takeiteasy/cccc/issues/487)) |
| Freeing something that never came from an allocator, `free(p + 1)` | Only blocks known to be freed are tracked |
| A pointer to a local that is [stored somewhere](borrow-lifetimes.md#pointers-to-locals) longer than the local lasts | It may be set again in time. [`--safety=dangling`](safety-dangling.md#dangling-pointers) finds these when run |
| A pointer into a struct that a call may free, as after `vec_push(v, 1)` | It might not. `@borrowed` code reports it |
| A pointer an unmarked function returns into its argument, `p = vec_at(v, 0)` | It might not point there. [`@from(v)`](borrow-lifetimes.md) says so |
| Anything in a function that uses `asm`, `goto *p` or `setjmp` | The function is skipped |
| Anything in a very large function with loops | The function is skipped[^size] ([#486](https://github.com/takeiteasy/cccc/issues/486)) |
| Members and elements past the first 64 in one function, or 16 pointers in one copied struct | Later ones are not followed ([#486](https://github.com/takeiteasy/cccc/issues/486)) |
| Two files that declare a function with different marks | Each file goes by its own declaration |

See [what `@borrowed` code cannot prove](borrow-strict.md#what-it-does-not-prove) for how this compares with Rust and safe-c. The run-time detectors [`uaf` and `leaks`](safety-memory.md) cover the paths a program takes in the VM.

[^size]: The limit is on the number of places where paths split or join, times the number of pointers: about 16 million. A function without loops has no limit.
