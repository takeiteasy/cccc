# Checked Pointers: libc Calls and Allocators

With `<cccc/checked.h>`, common libc calls are checked against the size they are given, with no annotation.

```c
#include <cccc/checked.h>
#include <string.h>

char a[8], b[16];
memcpy(a, b, sizeof b);    // traps: a has 8 bytes
strcpy(a, "too long!");    // traps: needs 10
```

A call is checked when the [size behind the pointer is known](checked-pointers-interfaces.md#which-sources-are-known). Unknown pointers are trusted.

## Functions

**Raw memory**

| Functions | Bytes each buffer must hold |
|---|---|
| `memcpy`, `memmove` (both buffers), `memset`, `memset_explicit` | `n` |
| `wmemcpy`, `wmemmove` (both), `wmemset` | `n` wide characters |
| `fread`, `fwrite` | `size * nmemb` |
| `read`, `write`, `pread`, `pwrite` | the length |
| `qsort` | `nmemb * size` |

**Strings, with a length** (the destination)

| Functions | Room needed |
|---|---|
| `strncpy`, `strxfrm`, `snprintf`, `vsnprintf`, `fgets`, `strftime`, `wcstombs` | the length, in bytes |
| `wcsncpy`, `swprintf`, `vswprintf`, `fgetws`, `mbstowcs` | the length, in wide characters |
| `getcwd`, `readlink`, `gethostname` | the length, in bytes |

**Strings, without a length** (the destination)

| Functions | Room needed |
|---|---|
| `strcpy`, `wcscpy` | the source's length + 1 |
| `strcat`, `wcscat` | both lengths + 1 |
| `strncat` | both lengths + 1, reading at most `n` of the source |

These measure the strings first, when the destination's size is known.

The buffer must hold the whole length, even if the call would touch less: `read(fd, a, 16)` into `char a[8]` traps although only 4 bytes may arrive.

## Rows and Members

Raw memory functions may use the whole variable. String functions stay inside the row or member named.

An [`ntarray`](checked-pointers-arrays.md#terminators) keeps its terminator: `memset` with the constant 0, and reading, may reach it, and may use the whole variable as above. Writing other data through an `ntarray` row or member stays inside it, short of the terminator.

```c
int m[2][4];
memset(m[0], 0, sizeof m);                        // ok

struct { char name[4], rest[12]; } s;
memset(s.name, 0, sizeof s);                      // ok
snprintf(s.name, sizeof s, "x");                  // traps: name has 4
```

For a member reached through a pointer, a raw memory function is checked against what the pointer has:

| `h` | `memset(h->name, 0, n)` |
|---|---|
| checked (`@single`, `@count`), or assigned from one | `n` must fit in what `h` points at |
| from `malloc`, as a local | `n` must fit in the allocation |
| a plain parameter, or computed by a call | not checked |

A string function is checked against the member itself, unless it is the last one, which may be longer than declared.

## Terminators

With `s` as `@ntarray @count(n)`, the terminator is one element past the count.

| Call | |
|---|---|
| `memcpy(d, s, n + 1)`, `write(fd, s, n + 1)` | ok: reads the terminator |
| `snprintf(s, n + 1, ...)`, `strcpy(s, text)` with `strlen(text) <= n` | ok: a string function ends it |
| `memset(s, 'x', n + 1)` | traps |
| `memcpy(s, text, strlen(text) + 1)` when that is `n + 1` | traps, though the last byte is a zero: use `strcpy` |

## Strings Without Bounds

An [`@ntarray` without bounds](checked-pointers-interfaces.md#strings-without-bounds) has the room its string takes, the null included for a string function or a read.

| With `s` an `@ntarray` holding `"hello"` | |
|---|---|
| `memcpy(d, s, strlen(s) + 1)`, `strcpy(s, "HELLO")` | ok |
| `strcpy(s, "a longer one")`, `strcat(s, "!")` | traps |
| `snprintf(s, 60, "x")`, `read(fd, s, 60)` | traps, however big the buffer is |

Declare a count for a buffer that is written to.

## Allocators

The result of `malloc`, `calloc`, `realloc` and `aligned_alloc` has a known size.

```c
void clear(int *p @array @count(n), int n);

clear(malloc(8), 8);             // traps: 8 bytes are not 8 ints
int *p = malloc(8);
memset(p, 0, 16);                // traps
p[9] = 0;                        // not checked: p is a plain pointer
```

A null result passes.

A store into a checked variable or member whose bounds name a variable or member is compared **only when a write to it follows** in the same run of statements, a test for null between them included:

```c
v->data = malloc(n);
if (!v->data) return 0;
v->len = n;                      // compared here
```

| Form | Compared |
|---|---|
| `v->data = malloc(4); v->len = 8;` | yes |
| `char *p @array @count(n) = malloc(4);`, `struct vec v = {malloc(4), n};` | yes |
| `p = malloc(4);` with `@count(8)` | yes |
| `p = malloc(4);` with `@count(n)`, `n` not written after | no |
| `v->data = malloc(4); if (!v->data) return 0; v->len = 8;` | yes |

A later access through the pointer is held to the allocation either way ([details](checked-pointers-interfaces.md#count-raised-later)).

## Calls Through Pointers

A call through a function pointer is checked as the libc function it points to. The pointer is compared with the functions of the same shape as the program runs.

```c
struct ops { void *(*copy)(void *, const void *, size_t); };
static const struct ops ops = {memcpy};

char a[4], b[16];
ops.copy(a, b, 8);               // traps
(*memcpy)(a, b, 8);              // traps
```

- Another function of the same shape is not checked.
- Where two libc functions are one, as `memcpy` and `memmove` are in a native macOS build, a pointer to either is checked as the first.
- Bounds on the pointer's own type replace the built-in ones for that parameter, right or wrong: with `void *(*f)(void *d @array @byte_count(2), const void *, size_t) = memcpy`, only 2 bytes of `d` are compared.

An allocator's result has its size here too:

```c
void *(*get)(size_t) = malloc;

int *p @array @count(8) = get(4);    // traps
```

- What any other function returns has no known size. For an allocator of your own, declare it on the pointer: `void *@array @byte_count(n) (*get)(size_t n) = pool_get;`.
- A [checked region](checked-pointers-regions.md) and the `dynamic_` casts accept `malloc(4)` but not `get(4)`, whose size is only known as the program runs. Use `assume_byte_count(get(4), 4)` there.

## Your Own Declarations

Bounds you declare replace the built-in ones for the parameters you annotate.

```c
void *memset_explicit(void * @array @byte_count(n * 2) s, int c, size_t n);
```

A function with a libc name gets no built-in bounds if it is `static`, is defined in the same file, or has other parameter types.

## Limitations

| Case | |
|---|---|
| Overrunning one member into the next with a raw memory function | not caught |
| The source of `strcpy` and the other string functions | not checked for a terminator |
| `sprintf`, `gets`, `memcmp`, `memchr`, `strncmp` and the source of `strncpy` | not checked |
| A call through a pointer to a function that the program does not declare, as when another library supplies it | not checked |

With `--plugin-opt=checked=off` none of this is checked.
