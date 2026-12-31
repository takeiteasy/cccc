# Layout and Diagnostic Attributes

`aligned`, `packed`, `mode`, `vector_size`, `may_alias`, `transparent_union`, `unused` and `deprecated`.

## `aligned(N)`

Sets a minimum alignment on a type, variable, member or function. `aligned` with no argument asks for the maximum useful alignment (16). `N` is a power of two. `[[gnu::aligned(N)]]` is equivalent.

```c
struct __attribute__((aligned(16))) vec4 { float x, y, z, w; };
int __attribute__((aligned(64))) cache_line;

struct Header {
    char a;
    int  b __attribute__((aligned(16)));   // offsetof(Header, b) == 16
};
```

| Rule | Detail |
|---|---|
| Positions | A struct or union body, a global or local variable, a function declaration or definition, and a member (declspec-prefix or declarator-suffix), including a bit-field (`int b : 5 __attribute__((aligned(16)));`) |
| Direction | On a member or struct, only raises alignment (`packed` lowers). On a typedef or a variable it sets the alignment, so it may lower it (`typedef long long ll __attribute__((aligned(4)))` and `long long w __attribute__((aligned(2)))` have alignments 4 and 2); repeated `aligned` on one declaration keeps the largest, and a variable's own request overrides its typedef's. A typedef of a struct, union or enum, tagged or not, lowers too; arithmetic on an enum gives its plain integer type. On a typedef of a type with no body yet (`struct S;`, `enum E : int;`) it is an error |
| Redeclaring a variable | A variable's request sticks: a later declaration without one leaves it alone, and one with a request takes the largest |
| Size of an aligned typedef | Unchanged: with `typedef struct { char c; } T __attribute__((aligned(16)));`, `sizeof(T)` is 1 and `_Alignof(T)` is 16. `aligned` on the body itself pads the size too |
| An enum definition | `enum __attribute__((aligned(16))) E { A };` has alignment 16, as in Clang. GCC ignores the attribute there, so a native build with GCC stops with a layout error; `typedef enum { A } E __attribute__((aligned(16)));` works with both |
| `_Alignas(N)` | An assignment, not a floor. It can raise alignment, but a value below the type's own is a compile error (`'_Alignas' specifiers cannot reduce alignment`). On a bit-field, parameter, typedef, function or `register` variable it is an error; use `aligned(N)`. On a parameter it works as on a variable, also in native builds with gcc, which has no such parameters itself; gcc refuses only a function that also has a parameter such as `int (*a)[n]` |
| Addresses | Honoured for globals, thread-locals, stack locals (including a by-value argument copy) and functions. The VM places up to a 4096-byte page alignment; larger values are placed at the page |
| `[[gnu::aligned(N)]]`, `[[gnu::packed]]` after a struct's closing `}` | Ignored, with a `-Wattributes` warning; the `__attribute__` spelling there is honoured |
| `[[...]]` after a bit-field width | Accepted (GCC and clang reject it) |
| A native build, `--emit=expanded`, `--emit=lowered` | A type-level or member `aligned`/`_Alignas` is re-emitted when it widens the layout, a typedef's `aligned` always, and a variable's `aligned` when it lowers (on every declaration of it); a bit-field's alignment is emitted as a trailing GNU attribute, never an `_Alignas` prefix |

`__alignof__(v)` and `_Alignof(v)` on a variable or member give its declared alignment; on any other expression, its type's alignment (including a typedef's `aligned(N)`). A result of a different type reports that type: `__alignof__(g + 1) == 4`, `__alignof__(g + g) == 64`.

## `packed`

Removes the padding between members and at the end of a struct or union.

```c
struct __attribute__((packed)) {
    char c;
    int i;   // directly follows c
};
```

| Rule | Detail |
|---|---|
| Only implicit alignment is removed | An explicit member `aligned(N)` or `_Alignas(N)` still applies and widens that member's offset and the aggregate's alignment. A member whose *type* is `aligned(N)` does not count as explicit |
| On one member | `int i __attribute__((packed));` packs that member alone: it gets alignment 1, or the `aligned(N)` written with it |
| Bit-fields | Each starts at the next free bit, even across a boundary of its declared type: packed `struct { int a : 3; int b : 30; int c : 5; }` is 5 bytes. Reading or writing one touches only the bytes that hold it |
| Unions | A packed union's alignment is lowered to 1 like a struct's |
| Enums | A packed enum uses the smallest of 1, 2, 4 or 8 bytes that holds every enumerator, signed only if one is negative; `enum __attribute__((packed)) E { A, B }` is 1 byte. A `: type` base wins. Enumerators stay `int` |
| `@packed` | Applies to the struct, union or enum being defined when written before the keyword, after it or after the closing `}`. So does `@aligned(N)`: `@aligned(16) struct S { ... } v;` aligns `S`. Without a body, `@aligned(32) struct S v;` aligns `v`, and `@packed` is ignored with a `-Wunknown-attributes` warning |
| `[[gnu::packed]]` | Same as `__attribute__`, but not after a definition's closing `}`, where GCC ignores it with a warning, nor before the keyword |
| `_Atomic` members | Work where packing misaligns them. A native build calls the atomic library for each access, which is slower than an aligned one |
| Native output | Kept in a native build, `--emit=expanded` and `--emit=lowered`, so layouts agree |

`#pragma pack(N)` is different: it caps a following aggregate's alignment at `N` rather than forcing 1, and the cap applies even to an explicit member `aligned(N)` or `_Alignas(N)` request. Bit-fields under it are laid out back to back, as in a packed struct.

## `mode(m)`

Replaces an integer or floating type with the one of the named machine mode, keeping its signedness and qualifiers. `__m__` spellings are accepted.

```c
typedef int register_t __attribute__((__mode__(__word__)));   // 64 bits
typedef unsigned int u8 __attribute__((mode(QI)));
```

| Mode | Type |
|---|---|
| `QI`, `byte` | 8-bit integer |
| `HI` | 16-bit integer |
| `SI` | 32-bit integer |
| `DI`, `word`, `pointer` | 64-bit integer |
| `TI` | 128-bit integer |
| `HF`, `SF`, `DF` | `_Float16`, `float`, `double` |
| `TF` | `long double`, where it is IEEE binary128 (Linux aarch64) |
| `XF` | `long double`, where it is the x87 format (x86_64) |
| `SC`, `DC` | `float _Complex`, `double _Complex` |
| `TC`, `XC` | `long double _Complex`, where `TF` or `XF` applies |
| `HC` | The size and alignment of a complex `_Float16`; arithmetic on it is an error |

Any other mode, or one of the wrong class for the type, is an error.

## `vector_size(N)`

Makes an integer or floating type a vector of `N` bytes. Operators work on every element at once in a native build. See [vectors.md](vectors.md).

```c
typedef float xmm __attribute__((vector_size(16)));
typedef float ymm __attribute__((vector_size(32), aligned(16)));   // aligned may lower it
```

## `may_alias`

Marks a type whose pointers may alias any other, for the host compiler. The VM does no type-based alias analysis, so it has no effect there; a native build keeps it on the typedef or the struct.

```c
typedef int __attribute__((may_alias)) aliasing_int;
```

## `transparent_union`

A parameter of such a union takes an argument of any member's type, a null pointer constant or a `void *` for a pointer member, or the union itself.

```c
typedef union {
    int  *ip;
    long *lp;
} __attribute__((transparent_union)) any_ptr;

int deref(any_ptr a);
deref(&some_long);
```

A host function receives the first member. As in gcc and clang, a union with a member larger than its first is left ordinary, with a `-Wattributes` warning.

## `unused`

Suppresses `-Wunused` on variables, functions, parameters, typedefs and labels. Spellings: `__attribute__((unused))`, `__attribute__((__unused__))`, `[[maybe_unused]]`.

```c
int __attribute__((unused)) x;
int [[maybe_unused]] y;
__attribute__((unused)) static void helper(void) {}
```

## `deprecated`

Warns under `-Wdeprecated` when the identifier is used, with an optional message. Spellings: `__attribute__((deprecated))`, `__attribute__((__deprecated__))`, `[[deprecated]]`.

```c
int __attribute__((deprecated("use bar instead"))) old_func(void);
int [[deprecated]] legacy_var;
```
