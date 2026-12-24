# Checked Pointers

Mark a pointer with what it points at, and every access through it is bounds checked.

```c
#include <cccc/checked.h>

int get(int *p @array @count(n), int n, int i) {
    return p[i];    // traps unless 0 <= i < n
}
```

A failed check prints a `CHECKED BOUNDS VIOLATION` report and exits 255. At a [REPL](repl.md) prompt it ends the line instead, and the session carries on. The bounds come from the declaration, so heap, stack and global memory are checked alike, in the VM and in a native build.

A pointer passed, returned or stored is compared with the bounds it moves into: see [calls, returns and stores](checked-pointers-interfaces.md), which also covers the bounds casts.

[Checked arrays](checked-pointers-arrays.md) such as `int a _Checked[8]` are bounded by their length.

[Checked regions](checked-pointers-regions.md) refuse unchecked pointers in a block, function or file.

[libc calls](checked-pointers-libc.md) such as `memcpy` and `strcpy` are checked too, with no annotation.

## Turning It On

| Way | Use |
|---|---|
| `#include <cccc/checked.h>` | In the files that declare checked pointers |
| `--plugin=checked` | Includes it in every input, without editing them; an error with `build` and `-fno-preprocess` |
| `--plugin-opt=checked=off` | Keeps the annotations and their compile errors, drops the runtime checks |

Once one input includes the header, every input given in the same command is checked. A file compiled on its own with `-c` is checked only if it includes it.

## Kinds

| Attribute | The pointer | Without bounds |
|---|---|---|
| `@single` | points at one object; arithmetic and `p[i]` are errors | checks that object, and NULL |
| `@array` | points into an array | unchecked |
| `@ntarray` | points into an array ending in a null element | [up to the first null](#strings-without-bounds) |

## Bounds

| Attribute | Valid range |
|---|---|
| `@count(n)` | `n` elements from `p` |
| `@byte_count(n)` | `n` bytes from `p` |
| `@bounds(lo, hi)` | from `lo` up to, not including, `hi` |
| `@bounds(unknown)` | not known, so [not checked](checked-pointers-regions.md#pointers-with-no-bounds) |

Bounds need `@array` or `@ntarray`, and a pointer takes one of them. The expression may name any parameter, sibling member (across [anonymous members](macros-attributes.md#arguments-that-name-other-declarations) too), global, earlier local or the pointer itself, and cannot call a function or assign. It is evaluated at each access. A negative count traps, and so does one whose size in bytes overflows; arithmetic inside the expression, such as `w * h`, wraps as it does anywhere in C.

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

Attributes on a prototype apply to the definition. Declarations that repeat them must agree.

Nested functions and [blocks](checked-pointers-interfaces.md#blocks) take the same attributes, and check the pointers they read from the enclosing function.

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

### Strings Without Bounds

An `@ntarray` with no bounds reaches as far as its first null element, found as it is used.

```c
char text[8] = "abc";
char *s @ntarray = text;

while (s[i]) i++;          // ok
*s = toupper(*s);          // ok: the element is not null
s[5];                      // traps: past the terminator
s[3] = '!';                // CHECKED TERMINATOR VIOLATION
```

| Access to `s[i]` | |
|---|---|
| Before the pointer, or past a null | traps |
| Read | allowed, the terminator included |
| Write over a non-null element | any value |
| Write over the terminator | only a null |
| `s[i]++`, `s[i] += c` | not of the terminator |

A plain local assigned from one follows the same rules from where the string pointer was, so `q--` may go back to there.

Either one [passed or stored where bounds are declared](checked-pointers-interfaces.md#strings-without-bounds) is compared up to its null.

How far a string was read is remembered, so a loop over a long one is cheap. These end that, and the next access looks for the null again:

| What happens | Remembered strings |
|---|---|
| A null is stored in the string, through any pointer or array | known up to that null |
| A libc call such as `memset` or `sprintf` writes to it | known up to where the call wrote |
| `free` or `malloc` is called | globals and members are forgotten |
| `strtok` or `strerror` is called | all forgotten |
| Your own function, or an unknown one, is called | globals, members and any string passed as non-`const` are forgotten |

A loop over a global or member that calls your own function for each character is therefore slow on a long string: copy the pointer to a local first.[^scan]

## Plain Locals and Parameters

A plain pointer local or parameter assigned from a checked pointer takes its range, and is checked against it.

```c
int *p @array @count(4) = buf;
int *q = p + 1;    // q may reach the three elements from here
q++;               // the range stays
q[9];              // traps
q = other;         // not from a checked pointer: q is unchecked again
```

| Rule | Detail |
|---|---|
| Sources | A pointer with a range (`p + n`, `&p[i]`), a member or call result with one, or another local that took one |
| Which counts | The last assignment that ran: after `if (c) q = p;`, `q[i]` is checked only if `c` was true |
| Conditions | `c ? p : r`, `p ?: r` and `({ ...; p; })` take the range of the value chosen, assigned or accessed directly: `(c ? p : r)[i]` |
| Parameters | A plain parameter starts with no range: what the caller passed is not checked until the function assigns it |
| When it is read | At the assignment: a later change to `n` in `@count(n)` does not move `q`'s range |
| Copying | Never traps; a range that is not one (a negative count) traps at the access |
| Terminators | A range from an `@ntarray` keeps its readable terminator and its guard. One without bounds gives [the string rules](#strings-without-bounds) |

A local or parameter is left unchecked if it is `static`, `volatile` or `_Atomic`, if its address is taken, or if `asm`, a block or a nested function uses it.

## What Is Not Checked

| Case | Example |
|---|---|
| A plain global, including one declared at a [REPL](repl.md) prompt | `int *g; g = p; g[9];` |
| What a caller passed in a plain parameter | `int f(int *q) { return q[9]; }` |
| A [plain array](checked-pointers-arrays.md), and a plain local assigned from one | `int *q = buf; q[9];` |
| Passing or storing a pointer [whose range is not known](checked-pointers-interfaces.md#which-sources-are-known) | `f(opaque())` |
| The inner levels of `int **` | `(*pp)[i]` |
| The inner indexes of a plain pointer to arrays: [only as far as the array it came from](checked-pointers-arrays.md#limitations) | `int (*m)[4]`, `m[0][9]` |
| `__atomic_*` calls, and [some library calls](checked-pointers-libc.md#limitations) | `sprintf(p, "%s", src)` |

`&p[i]` and `&p->x` compute an address without accessing it, so they are not checked.

[^scan]: Not noticed: a null written by another thread, by `asm`, by a `cleanup` handler, or by a store of another size (`*(int *)s = 0`), and one your own function writes into a local's string without being passed it.
