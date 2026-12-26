# GNU Function and Allocation Attributes

Purity, optimization, sentinel, allocation, designated-init and unavailable attributes.

| Attribute | VM effect | Native effect | Diagnostic |
|---|---|---|---|
| `pure` | An unused call is skipped | Forwarded to the host `cc` | `-Wattributes` on a `void` function |
| `const` | An unused call is skipped | Forwarded | `-Wattributes` on a `void` function |
| `optimize(...)` | Ignored with `-Wignored-features` | Forwarded where the host has it (gcc); clang ignores it | |
| `sentinel`, `sentinel(N)` | Call-site check | | `-Wsentinel` (in `-Wall`) |
| `alloc_size(n)`, `alloc_size(n,m)` | Marks heap allocators for `__builtin_object_size` | | |
| `malloc` | None | Forwarded | |
| `malloc(fn)`, `malloc(fn, n)` | None | Forwarded to gcc 11 and later | `-Wattributes` on a position that is not a pointer |
| `designated_init` | Parse-time check | | `-Wdesignated-init` (on by default) |
| `unavailable`, `unavailable("msg")` | A call is an error | | |

`__has_attribute` returns 1 for `pure`/`__pure__` and `const`/`__const__`; for `optimize` both `__has_attribute` and `__has_c_attribute` return 1.

## `pure` and `const`

`pure` promises no side effects but allows reading global state; `const` is stronger: the result depends only on the arguments. A function with an endless loop or an observable effect is neither.

| Rule | Detail |
|---|---|
| Unused result | The VM skips the call, direct, through an attributed function pointer or into the host. Arguments are still evaluated |
| `void` return | Ignored with `-Wattributes` |
| Native output | A native build, `--emit=lowered` and `--emit=expanded` put `__pure__`/`__const__` on function declarations, not on function-pointer types or nested functions |

| Spellings |
|---|
| `__attribute__((pure))`, `__attribute__((__pure__))`, `[[gnu::pure]]` |
| `__attribute__((const))`, `__attribute__((__const__))`, `[[gnu::const]]` |

## `unsequenced` and `reproducible`

The C23 function-type attributes. cccc recognises them and changes nothing: every call runs, and native output does not carry them.

```c
int square(int n) [[unsequenced]];
int (*hash)(int) [[reproducible]];
```

| Spelling | Accepted |
|---|---|
| `[[unsequenced]]`, `[[gnu::unsequenced]]` | After a function declarator's parameter list. Anywhere else, `-Wattributes` |
| `__attribute__((unsequenced))` | Anywhere |

`__has_c_attribute` returns `202311L` for both.

## `optimize`

Syntax-checked, then ignored in the VM with `-Wignored-features`, because there is no optimiser. `--emit=expanded` and a native build forward it to hosts that have the attribute (gcc) and drop it on those that do not (clang). A malformed argument is still an error.

| Spelling | Accepts |
|---|---|
| `__attribute__((optimize("O2")))` | `"O0"` to `"O4"`, optional leading `-` |
| `[[cccc::optimize(3)]]` | Integer 0 to 4 |
| `[[cccc::optimize(2)]]` | Shorthand |

## `sentinel`

A variadic function that needs a `NULL`-terminated argument list (like `execl`). Bare `sentinel` wants the last argument to be `NULL`; `sentinel(N)` allows `N` more arguments after it.

```c
void run(const char *path, ...) __attribute__((sentinel));

int main(void) {
    run("/bin/ls", "-l", (void*)0);   // ok
    run("/bin/ls", "-l", 0);          // warns: bare 0 is not a pointer
    run("/bin/ls", "-l");             // warns: missing sentinel in function call
}

void run2(const char *path, ...) __attribute__((sentinel(1)));
// run2("/bin/ls", "-l", (void*)0, extra_flag);   // ok
```

| Rule | Detail |
|---|---|
| What satisfies it | A literal or constant-folded pointer null: `NULL`, `(void*)0`, `(T*)0`, `nullptr`. A variable holding `NULL` still warns (a syntactic check, like GCC's) |
| Bare `0` | Warns distinctly: it need not fill a pointer-sized slot |
| Too few arguments to reach the sentinel position | "not enough variable arguments to fit a sentinel" |
| Non-variadic function | `-Wattributes` warns at the declaration |

## `alloc_size`

Marks a function as returning an allocation whose byte size is argument `n` (1-based), or the product of `n` and `m` (a `calloc`-style `nmemb * size`). It is how `__builtin_object_size` and `__builtin_dynamic_object_size` recognise heap allocators, so any function, including your own arena allocator, takes part once annotated; a same-named function with no attribute stays untracked. libc's `malloc`, `calloc`, `realloc` and `aligned_alloc` carry it.

```c
#include <stdlib.h>

void *arena_alloc(size_t n) __attribute__((alloc_size(1)));
void *arena_alloc(size_t n) { return malloc(n); }

int main(void) {
    char *p = arena_alloc(64);
    __builtin_object_size(p, 0);   // 64

    void *my_malloc(int n);        // lookalike, no attribute
    __builtin_object_size(my_malloc(64), 0);   // (size_t)-1: untracked
}
```

## `malloc`

Marks a function as returning a fresh, non-aliasing pointer. The VM does not use it, and it does not imply `nonnull` (an allocator may return `NULL`). A native build, `--emit=lowered` and `--emit=expanded` put `__malloc__` on function declarations. libc's `malloc`, `calloc` and `aligned_alloc` carry it; `realloc` does not, since it may return their input block.

`malloc(fn, n)` names the function that releases the result, through its argument `n` (1 when left out). It promises nothing about aliasing. A function may carry several, and `fn` must be declared first.

```c
void db_close(Db *db);
__attribute__((malloc(db_close, 1))) Db *db_open(const char *path);
```

gcc uses it for `-Wmismatched-dealloc`, such as `free(db_open("x"))`, when it compiles the lowered C with warnings on. clang ignores the attribute, so it is left out there.

## `designated_init`

Requires every initializer of a struct type to use `.field = value`. It guards ABI-facing structs against field reordering.

```c
struct point { int x, y; } __attribute__((designated_init));

struct point a = {.x = 1, .y = 2};  // ok
struct point b = {1, 2};            // warns: positional
struct point c = {.x = 1, 2};       // warns: positional tail
struct point d = {0};               // warns
struct point e = {};                // ok: no elements
```

A braceless copy (`struct S a = b;`) is never flagged. The warning is on by default; `-Wno-designated-init` silences it and `-Werror=designated-init` makes it an error.

## `unavailable`

`__attribute__((unavailable))` or `unavailable("message")` makes a call to the function an error, unless the call is in a statically dead branch. The address of an unavailable function can be taken.
