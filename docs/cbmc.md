# Checking a program with CBMC

`--emit=cbmc` prints a program as C for [CBMC](https://www.cprover.org/cbmc/), a
bounded model checker: it looks for inputs that break an `assert`, leave an
array or divide by zero, instead of running the program on some of them.

```bash
cccc --emit=cbmc sum.c > sum.cbmc.c
cbmc sum.cbmc.c --unwind 6
```

cccc never starts CBMC. Install it with `brew install cbmc`, or from its
[releases](https://github.com/diffblue/cbmc/releases).

## Example

```c
#include <assert.h>

struct Buf { int len; int data[4]; };

static int sum(struct Buf *b) {
    int s = 0;
    for (int i = 0; i <= b->len; i++)       // should be <
        s += b->data[i];
    return s;
}

extern int nondet_int(void);                // any int, to CBMC

int main(void) {
    struct Buf b = {nondet_int(), {1, 2, 3, 4}};
#ifdef __CPROVER__
    __CPROVER_assume(b.len >= 0 && b.len <= 4);
#endif
    int s = sum(&b);
    assert(s <= 10);
    return 0;
}
```

CBMC reports the index at the line of `sum.c` it is on:

```
sum.c function sum
[sum.array_bounds.1] line 8 array.data dynamic object upper bound in b->data[(signed long int)i]: FAILURE
```

Comptime code has run: macros, methods, operators, generated functions and
blocks are checked as the C they become. Code from a macro is reported at the
line of the call.

## What to write

| In the source | Means |
|---|---|
| `assert(e)` | Report any input for which `e` is false |
| `extern int nondet_int(void);` | A function without a body returns any value of its type. To run the program too, define it in an `#ifndef __CPROVER__` |
| `__CPROVER_assume(e);` | Look only at inputs for which `e` holds |
| `#ifdef __CPROVER__` | Defined under `--emit=cbmc`, as in CBMC itself |

`__CPROVER_` functions need no declaration under `--emit=cbmc`, and are
undeclared in every other mode.

## Options for `cbmc`

| Option | Checks |
|---|---|
| `--unwind N` | Follows each loop `N` times. A longer loop is reported as an unwinding assertion |
| `--function f` | Starts at `f` with any arguments instead of at `main` |
| `--trace` | Prints the values that lead to a failure |
| `--no-signed-overflow-check` | Leaves out signed overflow, see below |

CBMC 6 checks array bounds, pointers, division by zero, shifts and signed
overflow by default. Older versions need `--bounds-check`, `--pointer-check`,
`--div-by-zero-check` and `--signed-overflow-check`.

## Differences from other modes

| | `--emit=cbmc` | A run or a native build |
|---|---|---|
| Signed overflow | Reported by CBMC's default checks | Wraps |
| Shift by the width or more | Reported | Uses the low bits of the count |
| Division by zero | Reported | Stops the program |
| `assert` in comptime code | Works while it holds; a failing one is an error without its text | Stops the comptime code |

## Limits

- A macro call spread over several lines is reported at its last line.
- A result covers only the loop counts, inputs and entry point CBMC was given.
- Through a pointer to a struct, CBMC checks an index against the whole struct:
  `b->data[4]` is missed if another member follows `data`. `b.data[4]` is
  reported.
- `cccc` safety options, `-1` to `-3`, do nothing here.
- Threads, inline assembly and `setjmp` are only as good as CBMC's support.
