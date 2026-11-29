# Vector Attributes

`vector_size`, `ext_vector_type` and the NEON attributes make SIMD vector
types from an integer or floating-point scalar. They run in the VM and lower
to `-c=native` output.

## Vector Size

`__attribute__((vector_size(N)))` or `[[gnu::vector_size(N)]]` turns an integer
or floating-point scalar into an `N`-byte vector; `N` is a power of two from the
element size up to 64, so `float` allows 4 to 64 and `char` 1 to 64. It works
before the type, after the type specifier, after the declarator, and in cast,
compound-literal and `sizeof` type-names. Before or after the specifier, it applies to the base type
of every declarator. After a declarator, it applies to the innermost scalar,
through pointers, arrays and function return types:

```c
#define VS __attribute__((vector_size(16)))

VS int a, *p;               // a: vector; p: pointer to a vector
int [[gnu::vector_size(16)]] b = {1, 2, 3, 4};
int c VS = {1, 2, 3, 4};    // after the declarator
int *q VS;                  // pointer to a vector
int arr[2] VS;              // array of two vectors
int mk(void) VS;            // function returning a vector
int n = sizeof((VS int){0});  // 16
```

A vector narrower than 16 bytes aligns to its size. Vector alignment follows
the host ABI, so locals, struct members and
`-c=native` output agree with the host compiler:

| Host | alignment of a 32- or 64-byte vector (layout, `__alignof__`) |
|---|---|
| aarch64 (macOS, Linux), macOS x86_64 | 16 |
| Linux x86_64 | the vector's size |

C11 `_Alignof(type)` and `_Alignas(type)` differ from that on Linux x86_64
under `--compiler-family=gcc`: gcc caps them at 16 for a wide vector, or for a
struct, union or array holding one, unless the type carries `aligned(N)`.
`-mavx` and `-mavx2` raise the cap to 32, `-mavx512f` to 64; CCCC accepts the
three flags (x86_64 only; elsewhere they warn and are ignored), defines
`__AVX__`, `__AVX2__` and `__AVX512F__` to match, and forwards them to the
`-c=native` compiler. `__alignof__`, `_Alignof expr` and
`--compiler-family=clang` always give the vector's size.

```c
typedef float v8f32 __attribute__((vector_size(32)));
_Alignof(v8f32);      // 16 (gcc, Linux x86_64); 32 with -mavx
__alignof__(v8f32);   // 32
```

Use `__alignof__(type)` when checking where a vector-bearing member lands.

## Vector Conversions

A vector converts implicitly (initializer, assignment, argument, return) only
to a compatible vector. A scalar and a vector never convert that way; a scalar
splats only as an arithmetic operand (`v + 1.0f`) or through a cast. An
explicit cast `(i4)q` always converts.

| `--compiler-family` | A vector converts to |
|---|---|
| `gcc` (default) | the same element type and lane count; `int4` to `unsigned4` is an error |
| `clang` | any vector of the same size (a bit cast), unless both are ext vectors, which need the same element type and lane count |

```c
typedef float v4 __attribute__((vector_size(16)));
typedef int   i4 __attribute__((vector_size(16)));

v4 q = {1, 2, 3, 4};
i4 a = (i4)q;   // explicit cast
i4 b = q;       // error under gcc; a bit cast under --compiler-family=clang
float f = q;    // error
```

## Vector Operators

Arithmetic, bitwise and comparison operators take two vectors that differ only
in signedness (`int4` and `unsigned4`). The result of arithmetic takes the left operand's type. A comparison
runs in one type and gives the -1/0 mask:

| `--compiler-family` | A comparison of `int4` and `unsigned4` runs as |
|---|---|
| `gcc` (default) | unsigned |
| `clang` | the left operand's type |

`c ? a : b` with such a pair of arms is an error under `gcc`. Under `clang` it
takes the type of the first arm.

```c
i4 a = {-1, 1, 5, 0};
u4 b = {1, 1, 1, 1};
i4 sum = a + b;   // an i4
i4 lt  = a < b;   // lane 0 is 0 under gcc, -1 under clang
```

## Ext Vectors

`__attribute__((ext_vector_type(N)))` is clang's vector of `N` lanes of an
integer or floating-point type. It goes where `vector_size` does, and unlike
it, `N` counts lanes and an ext vector takes component selectors in C:

```c
typedef float f4 __attribute__((ext_vector_type(4)));
typedef float f2 __attribute__((ext_vector_type(2)));
typedef int int4 __attribute__((ext_vector_type(4)));

f4 v = {1, 2, 3, 4};
f4 r = v.wzyx;          // (4, 3, 2, 1)
f2 h = v.hi;            // (3, 4)
v.xy = h;               // several lanes, with =
f4 s = v + 1;           // a scalar splats to every lane
int4 gt = v > 1;          // -1 where true, else 0 (int4: int ext_vector_type(4))
f4 t = (f4)(2.0f);      // (2, 2, 2, 2)
```

| Selector | Lanes |
|---|---|
| `.x` `.y` `.z` `.w`, or `.r` `.g` `.b` `.a` | 0 to 3 |
| `.s0` to `.sF` (also `.S0`) | 0 to 15 |
| `.lo` `.hi` | the low or high half |
| `.even` `.odd` | the even or odd lanes |

Letters combine (`.xyz`, `.s012`); one selector uses one set, so `.xg` is an
error. A `vector_size`
vector has no selectors, and converts to and from an ext vector with the same
shape.

| Lanes | Storage |
|---|---|
| a power of two | `N` lanes: `sizeof` is `N` times the element size |
| otherwise | the next power of two, exposing `N`: `sizeof` of three floats is 16 |

An ext vector is at most 64 bytes, and its element is not `_Bool`.

`neon_vector_type(N)` and `neon_polyvector_type(N)` are the Arm NEON types:
`N` lanes that fill 64 or 128 bits, with no selectors. A polynomial vector's
element is an unsigned 8-, 16- or 64-bit integer:

```c
typedef int            int32x2_t __attribute__((neon_vector_type(2)));
typedef unsigned char  poly8x8_t __attribute__((neon_polyvector_type(8)));
```

All three are clang-only. [`-E --output-compiler`](output-compiler.md) reports
them under `gcc`, and `-c=native` writes them as `vector_size` vectors, so the
output builds with either compiler.
