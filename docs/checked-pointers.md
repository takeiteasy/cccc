# Checked Pointers

Mark a pointer with what it points at, and every access through it is bounds checked.

```c
#include <cccc/checked.h>

int get(int *p @array @count(n), int n, int i) {
    return p[i];    // traps unless 0 <= i < n
}
```

A failed check prints a `CHECKED BOUNDS VIOLATION` report and exits 255. The bounds come from the declaration, so heap, stack and global memory are checked alike, in the VM and in a native build.

## Turning It On

| Way | Use |
|---|---|
| `#include <cccc/checked.h>` | In the files that declare checked pointers |
| `--plugin=checked` | Includes it in every input, without editing them; an error with `repl`, `build` and `-fno-preprocess` |
| `--plugin-opt=checked=off` | Keeps the annotations and their compile errors, drops the runtime checks |

## Kinds

| Attribute | The pointer | Without bounds |
|---|---|---|
| `@single` | points at one object; arithmetic and `p[i]` are errors | checks that object, and NULL |
| `@array` | points into an array | unchecked |
| `@ntarray` | points into an array ending in a null element | only the terminator |

## Bounds

| Attribute | Valid range |
|---|---|
| `@count(n)` | `n` elements from `p` |
| `@byte_count(n)` | `n` bytes from `p` |
| `@bounds(lo, hi)` | from `lo` up to, not including, `hi` |

Bounds need `@array` or `@ntarray`, and a pointer takes one of them. The expression may name any parameter, sibling member, global, earlier local or the pointer itself, and cannot call a function or assign. It is evaluated at each access. A negative count traps, and so does one whose size in bytes overflows; arithmetic inside the expression, such as `w * h`, wraps as it does anywhere in C.

```c
struct buffer {
    char *data @array @count(len);    // a later member is fine
    int   len;
};

int sum(int *p @array @bounds(p, end), int *end) {
    int total = 0;
    while (p < end)
        total += *p++;
    return total;
}
```

`count` is measured from the pointer's current value: after `p = p + 2`, `count(4)` means four elements from the new `p`. For a pointer that moves, use `bounds`.

## Where Attributes Go

| Declaration | Example |
|---|---|
| Parameter | `int *p @array @count(n)` |
| Local or global | `int *p @array @count(4) = buf;` |
| Struct or union member | `int *data @array @count(len);` |
| Return value, after the `*` | `int * @array @count(n) window(int *base, int n);` |
| Typedef | `typedef int * @array @count(4) four_ints;` |

Attributes on a prototype apply to the definition. Declarations that repeat them must agree. Members of a struct defined inside a function body cannot have them.

Blocks and nested functions check the pointers they read from the enclosing function. Their own parameters cannot have attributes.

## Terminated Arrays

An `@ntarray` can read one element past its count, the terminator, but only a null can be stored there.

```c
char text[4] = "abc";
char *s @ntarray @count(3) = text;

s[3];          // ok: reads the terminator
s[3] = 0;      // ok
s[3] = 'x';    // CHECKED TERMINATOR VIOLATION
s[3] += 1;     // bounds violation: updates stop at the count
```

## What Is Not Checked

| Case | Example |
|---|---|
| A plain pointer copied from a checked one | `int *q = p; q[9];` |
| Passing, returning or assigning a checked pointer: the two sets of bounds are not compared | `f(p)` |
| A pointer chosen by a condition | `(c ? p : q)[i]` |
| The inner levels of `int **` | `(*pp)[i]` |
| The inner indexes of a pointer to arrays: only the row is checked | `int (*m)[4]`, `m[0][9]` |
| Library and `__atomic_*` calls | `memcpy(p, src, n)` |

The REPL does not run compile-time passes, so nothing typed there is checked.

`&p[i]` and `&p->x` compute an address without accessing it, so they are not checked.
