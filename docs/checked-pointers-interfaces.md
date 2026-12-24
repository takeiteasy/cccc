# Checked Pointers: Calls, Returns and Stores

When a pointer moves into a declaration with bounds, those bounds are compared with what is known about the pointer.

```c
#include <cccc/checked.h>

void clear(int *p @array @count(n), int n);

int small[2];
clear(small, 8);    // traps: small has 2 elements, the call claims 8
```

The new range must lie inside the old one, or the program prints `Checked-pointer bounds exceed the source's` and exits 255.

## What Is Compared

| Where | Example |
|---|---|
| Call arguments, against the parameter's bounds | `clear(small, 8)` |
| `return`, against the function's return bounds | `return small;` from `int * @array @count(8) f(void)` |
| Assignments and initializers of checked variables | `int *p @array @count(8) = small;` |
| Stores into checked members | `v.data = small; v.len = 8;` |

Return bounds are about the arguments the function was called with: changing `n` in the body does not change what `@count(n)` promises.

## Function Pointers

A function type takes bounds as a function does, and calls through it compare them.

```c
void (*each)(int * @array @count(n) p, int n) = visit;
each(small, 8);                // traps
typedef void visit_fn(int * @array @count(n) p, int n);
```

A function or function pointer cannot move into a type that declares other bounds for a parameter or the return value: that is a compile error, with `checked=off` too. A side with no bounds agrees with any. A written cast converts, except in a `static` or file-scope initializer.

## Blocks

A block type takes bounds as a function type does. A call through it compares them, and its result has the range its return type declares.

```c
int (^sum)(int * @array @count(n) p, int n) = ^(int * @array @count(n) p, int n) {
  int s = 0;
  for (int i = 0; i < n; i++)
      s += p[i];
  return s;
};
int two[2] = {1, 2};
sum(two, 3);                   // traps
```

- The call follows the type of the block variable; accesses in the body follow the literal's own attributes. A literal without attributes leaves its parameters unchecked inside, whatever type it is assigned to.
- Blocks that declare different bounds do not convert, as function pointers do not.
- A literal's written return type takes bounds from a typedef: `^two_ints(void) { ... }`. An inferred one has none.

## Which Sources Are Known

| Source | Range |
|---|---|
| A checked pointer with bounds, or a call with return bounds | what it declares |
| A [plain local or parameter](checked-pointers.md#plain-locals-and-parameters) assigned from one | the range it took |
| An array (fixed or variable-length), a string literal, `buf + 1`, `&buf[i]` | the whole array |
| A member array or a row (`h.data`, `m[i]`) | that member or row |
| `&x` | the variable |
| `malloc`, `calloc`, `realloc`, `aligned_alloc` | the size asked for ([when stored](checked-pointers-libc.md#allocators)) |
| A plain local assigned from any of the five above | that object, only for this comparison |

An `@ntarray` without bounds gives [its string](#strings-without-bounds).

Anything else is trusted: a plain global, or a plain parameter that was not assigned. So are an array or union member that may be longer than declared (the last member of a struct, reached through a pointer), and `&x` of a struct ending in a flexible array.

A null pointer passes, whatever bounds it is given. So does an empty range (`count(0)`).

An `@ntarray` target also needs room for its terminator, so `char t[3] = "ab"` cannot be passed as `@ntarray @count(3)`. An `@ntarray @count(3)` cannot be passed as `@array @count(4)`: the terminator could then be overwritten.

## Strings Without Bounds

An [`@ntarray` without bounds](checked-pointers.md#strings-without-bounds) is as long as its null says. It is read up to the null, and only as far as the target asks.

```c
void chars(char *p @array @count(n), int n);
void view(const char *p @array @count(n), int n);

void f(char *s @ntarray) {        // s is "hello"
    chars(s, 5);                  // ok
    chars(s, 6);                  // traps: 5 characters before the null
    view(s, strlen(s) + 1);       // ok: a const target may read the null
    char *t @array @count(9) = s; // traps
}
```

| Where it goes | Compared |
|---|---|
| A parameter, return value or `dynamic_` cast | what the target's bounds ask for |
| A checked variable or member | the whole string is read, and that is its range |
| Another `@ntarray` without bounds | nothing |

A writable target cannot take the null unless it is an `@ntarray`. So a function that fills or appends to a buffer needs a count, not a string:

```c
void greet(char *s @ntarray) { strcat(s, ", world"); }                    // traps
void greet_in(char *s @ntarray @count(n), int n) { strcat(s, ", world"); } // checked against n
```

## Count Written After the Pointer

A stored pointer is checked after the writes to its count that follow it.

```c
v.data = small;    // small has 2 elements
v.len  = 8;        // traps here, against the final count
```

| Store | Checked |
|---|---|
| In an initializer or compound literal | after all of it, whatever the member order |
| In a statement | after the last following write to a name its bounds use |
| Followed by writes to other variables or members | still waits for its count |
| Followed by a call, a branch, a loop, a label, or a change to the pointer or its object | at that point, with the count as it is |

Keep a pointer and its count together. `v.data = small; log(); v.len = 2;` is checked before `log()`, against the old `v.len`, and may trap although the program is correct.

A leave on a null pointer (`return`, `goto`, `break`, `continue`, `exit` or `abort`) does not end the group:

```c
v.data = malloc(n * sizeof(int));
if (!v.data) return false;
v.len = n;                     // checked here
```

## Count Raised Later

A count raised after that is checked where the pointer is used. The pointer keeps the range it was stored from, so growing the count first is fine:

```c
v.data = small;                // two elements
log();
v.len = 8;                     // no check yet
v.data[5] = 0;                 // traps

v.cap *= 2;                    // fine: v.data is replaced next
v.data = realloc(v.data, v.cap * sizeof(int));
```

| Pointer | Keeps its range |
|---|---|
| A local, or a member of a local struct, whose address is never taken | until it is given another value |
| A global, a `static`, a member reached through a pointer, or one whose address is taken | until it is given another value, or a call may have resized what it points at |

Any call may have, except to common C library functions such as `printf`, `strlen`, `memcpy`, `malloc` and `free`.[^forget]

```c
g.data = small;
puts("ready");
g.len = 8;
g.data[5] = 0;                 // traps

g.data = small;
my_log();                      // may have reallocated g.data
g.len = 8;
g.data[5] = 0;                 // not caught
```

A global, a `static` or a member reached through a pointer is also compared when the function returns, if its count was written later than the pointer:

```c
int init(struct vec *v) {
    if (!(v->data = malloc(8))) return 1;
    v->len = 100;
    return 0;                  // traps
}
```

A count that the function does not write is left to the caller.

## Static Initializers

The initializer of a `static` or file-scope pointer is data, so an overrun is a compile error, not a trap.

```c
int small[2];
struct vec { int *data @array @count(len); int len; };

int *p @array @count(8) = small;    // error: bytes 0 to 32 of small, which has 8
struct vec v = {small, 8};          // error, naming v.data
```

It covers globals, `static` and `_Thread_local` variables, compound literals, tables of structs, and lines typed at the REPL.

| | |
|---|---|
| Compared with | the whole variable pointed into, not the member or row named |
| `@count`, `@byte_count` | a constant, or an integer member of the same struct, alone or in an expression |
| `@bounds(lo, hi)` | both ends constant addresses in the variable pointed into; `data + len` may use members |
| Left alone | a null pointer, a count that is not a constant (`@count(n)` with `int n = 9;`), a bit-field count, anything in a union |

`--plugin-opt=checked=off` turns the error off.

## Bounds Casts

A cast gives an unchecked pointer a range.

```c
int *raw = opaque();
int *a = assume_count(raw, n);                 // trusted
int *b = dynamic_count(a, k);                  // traps unless a has k elements
dynamic_check(i < n);                          // traps when false
```

| Cast | The range |
|---|---|
| `assume_count(p, n)` / `dynamic_count(p, n)` | `n` elements from `p` |
| `assume_byte_count(p, n)` / `dynamic_byte_count(p, n)` | `n` bytes from `p` |
| `assume_bounds(p, lo, hi)` / `dynamic_bounds(p, lo, hi)` | from `lo` to `hi` |

- `assume_` is believed. `dynamic_` compares the claim with `p`'s own range.
- A `dynamic_` cast of a pointer that can never have a range is a compile error. One that has none when it runs traps.
- A `void *` takes the `_byte_count` casts. For `malloc`, cast first: `dynamic_count((int *)malloc(n * 4), n)`.
- `dynamic_check(cond)` cannot have side effects in `cond`.

With `--plugin-opt=checked=off` the casts give back `p`, `dynamic_check` does nothing, and the casts' compile errors stay.

## Casts to a Typedef

A written cast to a typedef with bounds is compared and checked like a store into a variable of that type.

```c
typedef int * @array @count(2) two_ints;

((two_ints)raw)[5] = 1;        // traps: two elements
two_ints t = (two_ints)one;    // traps if `one` is known to hold one int
```

## Limitations

| Case | |
|---|---|
| A [count raised later](#count-raised-later), for a pointer that other code can change: after a call to your own function, a move such as `g.data++`, or from another line of a REPL | not caught |
| The same for a pointer in an array of pointers | not caught |
| The same at return, for all but the last struct a loop filled in | not caught |
| A `static` initializer that overruns a member or row but not the variable, `@count(20) = s.name` | not caught |
| A union in a `static` initializer | not checked |
| A choice that includes the pointer stored to, `p = c ? p + 1 : q` | not compared |
| `-2` | reports leaks ([#402](https://github.com/takeiteasy/cccc/issues/402)) |
| `-3` | a program with checked attributes of its own fails to compile ([#400](https://github.com/takeiteasy/cccc/issues/400)) |

[^forget]: So may a call through a pointer, a block call and an atomic operation. In a function with `asm`, only the first kind of pointer keeps its range.
