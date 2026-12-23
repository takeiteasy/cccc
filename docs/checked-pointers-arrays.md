# Checked Arrays

Mark an array as checked, and every index into it is bounds checked against its length.

```c
#include <cccc/checked.h>

int main(void) {
    int grid _Checked[3][4] = {0};
    int row = 3;            // imagine this came from input
    grid[row][0] = 1;       // traps: there are three rows
}
```

This is part of [checked pointers](checked-pointers.md). A plain `int a[3]` is not checked.

## Spellings

| Checked C | Attribute | Meaning |
|---|---|---|
| `int a _Checked[3]` | `int a[3] @array` | A checked array |
| `char s _Nt_checked[8]` | `char s[8] @ntarray` | A checked array whose last slot is a terminator |

Both work on locals, globals, `static`s, members, parameters and typedefs. `_Checked` needs `#include <cccc/checked.h>` in the file: `--plugin=checked` alone gives only the attributes.

```c
typedef char name_t _Nt_checked[16];
struct user { name_t name; int ids _Checked[4]; };
```

The length is the bound, so `@count`, `@byte_count` and `@bounds` on an array with one are errors.

## What Is Checked

| Case | Rule |
|---|---|
| Each dimension | `m[i][j]` checks `i` against the rows and `j` against the row |
| Variable length | The length the declaration ran with: a later change to `n` in `int a _Checked[n]` does not move it |
| Parameter `int a[n] @array` | `n` elements, read at each access like `@count(n)` |
| Decay | `int *p = a;`, `f(a)` and `return` keep the bounds, as for a [checked pointer](checked-pointers.md#plain-locals-and-parameters) |
| A row | `int *r = m[1];` and `f(m[1])` are bounded by the row |
| End of the array | `&a[3]` and `m[3]` as an end pointer do not trap |
| Constant index | An index that is a constant inside a local, global or member array has no run-time check |

Raw memory calls such as `memset` and `memcpy` may cover the whole variable an array is in, so `memset(m[0], 0, sizeof m)` is fine. [libc calls](checked-pointers-libc.md) has the rules.

## Terminators

The last slot of an `_Nt_checked` array can be read, and only a null stored in it.

```c
char s _Nt_checked[4] = "abc";
s[3];                       // ok: reads the terminator
s[3] = 'x';                 // CHECKED TERMINATOR VIOLATION
memset(s, 0, sizeof s);     // ok: zeroing keeps the terminator
memcpy(s, "abcd", 4);       // traps
```

`memset`, `memset_explicit` and `wmemset` may reach the slot when the value is the constant 0.

| Rule | Detail |
|---|---|
| Initializers | `char s _Nt_checked[3] = "abc";` is a compile error: no room is left |
| Rows | Only the innermost row of `char s _Nt_checked[2][8]` has a terminator |
| Elements | Scalars or pointers, not structs or unions |

## Arrays of Checked Pointers

The array and the pointers in it are separate. An attribute after the `*` is the pointer's; one on the name is the array's.

```c
int * @array @count(2) slots[4] @array;    // four checked slots, each a pointer to two ints

slots[i] = two;      // i is checked; two is compared with count(2)
slots[i][j] = 1;     // i and j are both checked
```

The array does not have to be checked for its pointers to be.

## Pointers to Arrays

A pointer to rows keeps each row's length.

```c
int m _Checked[2][4] = {0};
int (*r)[4] = m;
r[0][4] = 1;        // traps: a row has four elements
f(r[0]);            // compared with f's bounds, as f(m[0]) is

int a _Checked[3] = {0};
int (*p)[3] = &a;
(*p)[3] = 1;        // traps
```

Naming a row through a pointer is checked even without an access: the row just
past the last is allowed, one further traps.

| Pointer | Rows are checked |
|---|---|
| Declared checked (`int (* @array @count(2) r)[4]`) | Always |
| Its rows spelled checked (`int (*r) _Checked[4]`) | Always |
| A plain local last assigned a checked array or `&array` | Yes |
| A plain local or parameter holding plain memory | No |

An attribute after `[4]` describes the row and one inside the parentheses describes the pointer, so `int (*r)[4] @array @count(2)` is an error.

`&a` of a checked array is bounded as `a` is, so `int *q = (int *)&a;` keeps the bounds. `(int *)m` over two dimensions still reaches the whole array.

`memset(r[0], 0, sizeof m)` may cover the whole array. A row first copied to `int *q = r[0];` is bounded by the row.

## Flexible Array Members

A checked flexible array member names its bounds.

```c
struct packet {
    int n;
    int data _Checked[] [[cccc::count(n)]];
};
```

## Limitations

| Case | Example |
|---|---|
| Terminators inside a larger write are not guarded | `memcpy(s, src, sizeof s)` over `char s[2][4]`; `memcpy(&v, src, 4)` over a struct |
| Compound literals and type names cannot be checked: `custom attribute 'array' is not valid here` | `(int _Checked[2]){1, 2}` |
| An `extern` array with no length in the file indexing it is unchecked | `extern int e[] @array;` |
| A plain array is not checked, nor is a pointer taken from it | `int a[3]; a[3] = 1;` |
| A plain pointer to rows that is a parameter, global or member is unchecked | `void f(int (*r)[4]) { r[0][4] = 1; }` |
| A checked pointer to rows guards their terminators only if the rows are spelled `_Nt_checked` | `char (* @array @count(2) r)[8] = s; r[0][7] = 'x';` |
| `@count` or `@single` on a pointer to variable-length rows does not check inside a row, and can trap valid accesses past the first ([#415](https://github.com/takeiteasy/cccc/issues/415)) | `int (* @array @count(2) r)[n]; r[0][n] = 1;` passes, `r[1][3] = 1;` can trap |
| Passing on the end of an inner row of a 3-D array through a pointer traps | `int (*r)[3][4] = m; f(r[1][3]);` |
| A checked array parameter with variable-length rows traps valid accesses past its first row ([#415](https://github.com/takeiteasy/cccc/issues/415)) | `void f(int n, int m[2][n] @array) { m[1][n - 1] = 0; }` |
