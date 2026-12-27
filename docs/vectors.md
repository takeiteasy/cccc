# Vectors

`__attribute__((vector_size(N)))` makes a type of `N` bytes that holds several numbers. Operators work on every element at once, and the host compiler turns them into SIMD instructions.

```c
typedef float f4 __attribute__((vector_size(16)));   // four floats

f4 a = {1, 2, 3, 4};
f4 b = a * a + 1;            // {2, 5, 10, 17}
b[0] = 7;                    // elements are indexed like an array
```

Operations need a native build (`cccc file.c -o prog`). `cccc run` and comptime code can store, copy and index vectors, but refuse to compute with them:

```text
error: vector arithmetic is not supported in the VM; build natively (bare cccc)
```

A `static` function that is never called may still contain them.

## The type

| | |
|---|---|
| Elements | An integer type, `__int128`, `_Float16`, `float`, `double` or `long double`; not `_Bool`, an enum or a `_BitInt` |
| Count | A power of two |
| Alignment | `N` on x86_64, at most 16 on aarch64; `aligned(M)` in the typedef sets it to `M` |
| Initializing | `{1, 2}` sets the first elements and zeroes the rest; inside another aggregate the inner braces may be left out |
| Copying | `b = a` copies the whole vector |
| `a[i]`, `&a[i]` | An element, and its address (`float *`) |
| `__has_attribute(vector_size)` | 0, so a header that tests for it takes its scalar path, which runs everywhere |

## Operators

`i` and `j` are vectors of `int`, `f` and `g` of `float`, `n` is an `int`.

| Operation | Example | Result |
|---|---|---|
| Arithmetic | `f + g`, `i % j`, `-f` | The operands' type |
| Bits (integer elements) | `i & j`, `~i`, `i << j`, `i << n` | The operands' type |
| With a scalar | `f * 2`, `1 + i` | The scalar is used for every element |
| Assignment | `i += j`, `i++` | As for a scalar |
| Comparison | `f < g`, `i == j` | A [mask](#comparisons-and-masks) |
| Choice of a whole vector | `n ? i : j` | One of the two |

`%`, the bit operators and shifts are errors on floating elements. A vector is not a condition: `if (i)`, `!i`, `i && j` and `i ? f : g` are errors.

Division by a zero element is undefined and traps on x86_64. A constant `i / 0` gives a `-Wdiv-by-zero` warning.

## Scalars must fit

A scalar operand is converted to the element type only when no value can be lost:

| Code | |
|---|---|
| `f * 0.5`, `f + 1`, `i + n` | accepted |
| `f + 0.1` | error: `0.1` is not exactly a `float`; write `0.1f` |
| `f + n` | error: write `(float)n` |
| a vector of `char` `+ 200` | error: does not fit |

## Mixing types

Vectors of different types do not convert into each other. A cast between types of the same size keeps the bits:

```c
i4 bits = (i4)f;                          // the floats' bit patterns
f4 magnitude = (f4)((i4)f & 0x7fffffff);  // clears the sign bits
long both = (long)(i2){1, 1};             // an integer of the vector's size
```

| Code | |
|---|---|
| `i = f`, `i + f` | error: needs a cast |
| `i + u`, with `u` of `unsigned` | accepted; the result has the left operand's type |
| `i = u` | error: needs a cast |
| `(i4)n` | error; `(i4){} + n` sets every element |

## Comparisons and masks

A comparison gives -1 (all bits set) for each element where it holds and 0 elsewhere. The result is a vector of signed integers of the elements' size, and can be stored in any integer vector of that shape. Combine masks with `&`, `|` and `~`, and select with them:

```c
i4 larger = (i > j) & i | ~(i > j) & j;   // the larger of each pair
```

Elements of different signs are compared as unsigned, as two ordinary `int` and `unsigned` values are. `-Wsign-compare` warns about it.

## Functions

Vectors are passed and returned by value, also through function pointers, `...` and blocks:

```c
f4 scale(f4 v, float by) { return v * by; }

float second = scale(a, 2)[1];     // elements of a result can be read
```

An argument must have the parameter's type: `scale(i, 2)` is an error. `cccc run` refuses to compile such a function or call; a function that takes a pointer to a vector runs there as long as it does no arithmetic.

## Rearranging and converting

`__builtin_shufflevector(a, b, ...)` picks elements by number, counting on from `a` into `b`. `__builtin_convertvector(v, type)` converts every element's value, where a cast keeps the bits:

```c
i4 mixed = __builtin_shufflevector(i, j, 0, 4, 1, 5);  // {i[0], j[0], i[1], j[1]}
i2 low   = __builtin_shufflevector(i, i, 0, 1);        // the first two elements
f4 values = __builtin_convertvector(i, f4);            // {1, 2} becomes {1.0f, 2.0f}
```

| Builtin | Rules | Host compiler |
|---|---|---|
| `__builtin_shufflevector` | Two vectors of one type; a power of two of constant indices; -1 leaves an element unspecified | clang, gcc 12 or later |
| `__builtin_convertvector` | The new type has as many elements | clang, gcc 9 or later |

`__has_builtin` answers 0 for both, because the VM lacks them.

## `_Atomic` vectors

Loading, storing, `+=` and `++` work on a whole vector. Its elements cannot be accessed on their own: copy the vector first.

## Differences from gcc and clang

| Code | cccc | gcc | clang |
|---|---|---|---|
| `i = f`, `i + f` | error | error | accepted |
| `i++` | accepted | accepted | error |
| `i < u` | unsigned | unsigned | the left operand's sign |
| `&i[1]` | accepted | accepted | error |
| `static i4 z = a + b` | error | error | accepted |

## Not supported

clang's `ext_vector_type`, `neon_vector_type` and `neon_polyvector_type`, and gcc's `__builtin_shuffle`.
