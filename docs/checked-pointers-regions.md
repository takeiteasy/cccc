# Checked Regions

Say "only checked pointers in here" for a block, a function or a stretch of a file, so code can move over one piece at a time.

```c
#include <cccc/checked.h>

_Checked int sum(int *p @array @count(n), int n) {
    int *raw;                    // error: an unchecked pointer
    int  tmp[4];                 // error: an unchecked array
    int  ok _Checked[4];         // fine

    _Unchecked {
        int *any = (int *)p;     // fine: the way out
    }
    return p[0];
}
```

## Marking a Region

| Form | Covers |
|---|---|
| `@checked` on a function or `{ }` block | The function, parameters and return type included, or the block |
| `_Checked` | The same, spelled as in Checked C: `_Checked int f(void)`, `void f(void) _Checked { }`, `_Checked { }` |
| `#pragma cccc checked begin` … `end` | What the file writes between them |
| `#pragma CHECKED_SCOPE on` / `off` | From there to the end of the file |
| `#pragma CHECKED_SCOPE push` / `pop` | Saves and restores `on` or `off` |

`@unchecked`, `_Unchecked` and `#pragma cccc unchecked begin` … `end` turn the rules off again. Regions nest, and the innermost wins. `@checked` also goes on a single declaration: `@checked int *g;`.

`@unsafe` on a function or block lifts the rules as well, for checked regions and the [borrow checker](borrow.md#turning-it-off) alike. Run-time bounds checks stay.

A `push` is an error without a `pop` in the same file, and so is a `pop` without a `push`.

A pragma covers its own file: not the headers it includes, and not the next line typed at the [REPL](repl.md) prompt. A region a header writes applies to that header. A file that uses a checked pragma must include the library itself, or the command fails when another of its files does.

## What a Region Refuses

| Rule | Example |
|---|---|
| A pointer declared with no [checked kind](checked-pointers.md#kinds): local, parameter, global, member or return value | `int *p;`, `int *f(void);` |
| An array that is not [`_Checked`](checked-pointers-arrays.md) | `int a[3];`, `char s[] = "hi";` |
| An `@array` or `@ntarray` pointer with no bounds | `int *p @array` |
| A written cast to a pointer type | `(char *)p` |
| An unchecked pointer becoming checked: initializer, assignment, argument or `return` | `int *p @single = opaque();` |
| An array compound literal | `(int[2]){1, 2}` |

Initializers of globals and `static` variables follow the same rules as those of locals. Only the first pointer level of a declaration is looked at. An array of pointers follows both the array and the pointer rules.

### What Passes

| Source or cast | Example |
|---|---|
| A checked pointer or array, `&x`, a string literal | `int *p @single = &x;` |
| A null pointer constant | `int *p @single = NULL;` |
| An allocator's result, its size compared as [elsewhere](checked-pointers-libc.md#allocators) | `int *p @single = malloc(4);`, `(int *)malloc(4)` |
| A [bounds cast](checked-pointers-interfaces.md#bounds-casts) | `assume_count(raw, n)` |
| Function pointers and blocks | `void (*f)(int)` |
| What a system header writes: its macros' casts, and types such as `jmp_buf` | `MAP_FAILED` |

## Pointers With No Bounds

`@bounds(unknown)` says a pointer's range is not known. It is not checked, and a region accepts any pointer into it.

```c
int *p @array @bounds(unknown) = opaque();
```

## Warnings Instead of Errors

`--plugin-opt=checked-regions=warn` reports each violation as a warning, to see them all at once. `-Werror` makes them errors again.

The rules apply with `--plugin-opt=checked=off` too, which only drops the run-time checks.

## Calls into Unchecked Code

A region accepts calls to functions that use plain pointers. `--plugin-opt=checked-calls=warn` reports them, and `=error` refuses them:

```c
int  sink(int *p, int n);
int *make(int n);

@checked void f(int *a @array @count(n), int n) {
    sink(a, n);   // a checked pointer passed to unchecked parameter 1 of 'sink' loses its bounds
    make(n);      // a call to 'make', which returns an unchecked pointer
}
```

A call that passes no checked pointer is reported once, for the first plain pointer its function takes or returns. To silence a function, give its declaration checked pointers, or vouch for it with `@trusted` on any of its declarations in the file:

```c
@trusted int sink(int *p, int n);
```

| Not reported | Why |
|---|---|
| Functions of `<...>` headers | libc's all use plain pointers |
| Calls through a function pointer or block | There is no declaration to mark |
| Arguments passed through `...` | They have no parameter to check |
