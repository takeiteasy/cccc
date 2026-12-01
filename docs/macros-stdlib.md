# Macro Standard Library

Ready-made macros bundled in `reflection.h`.

## Macro Standard Library

`include/cccc/reflection.h` ships a bundled set of helpers for common
macro-author tasks. Because reflection.h is implicitly included in every
macro/comptime TU, these are available without any extra `#include`. The

### String and Memory Wrappers

Thin AST wrappers over `memcpy`, `strlen`, and `strcmp`:

```c
Node *dst, *src, *n;
Memcpy(dst, src, n);      // memcpy(dst, src, n)
Node *str;
Strlen(str);              // strlen(str)
Node *a, *b;
Strcmp(a, b);             // strcmp(a, b)
```

`<string.h>` is always declared in the comptime TU so these work without
additional includes.

### `ForeachMember(type, varname, body)`

Host-side loop over every struct/union member:

```c
[[cccc::comptime]]
void print_offsets(void) {
    Type *ty = GetType("MyStruct");
    ForeachMember(ty, m, {
        // m is a Member* — use MemberName(m), MemberOffset(m), etc.
        int off = MemberOffset(m);
    });
}
```

Each iteration executes `body` at compile time with `varname` bound to the
current `Member *`.

### `OffsetofChain(type, ...)`

Sum offsets through a chain of nested struct fields:

```c
Type *ty = GetType("Outer");
int off = OffsetofChain(ty, "inner", "x");
// equivalent to offsetof(Outer, inner) + offsetof(Inner, x)
```

Returns `-1` if any field name in the chain is not found.

### FP-Style Array Generators

`GenerateSum`, `GenerateMap`, `GenerateReduce`, and `GenerateFilter`
publish typed array helpers for a given element type. Call from a comptime
function invoked at file scope:

```c
[[cccc::comptime]]
void setup_int_helpers(void) {
    Type *int_ty = GetType("int");
    GenerateSum(int_ty);    // int sum_int(int *arr, size_t n)
    GenerateMap(int_ty);    // void map_int(int *arr, size_t n, int *out, int (*f)(int))
    GenerateReduce(int_ty); // int reduce_int(int *arr, size_t n, int init, int (*f)(int, int))
    GenerateFilter(int_ty); // void filter_int(int *arr, size_t n, int *out, size_t *out_n, bool (*pred)(int))
}
setup_int_helpers();
```

`GenerateMap` and `GenerateFilter` use caller-provided output buffers
(no `malloc`). `GenerateFilter` sets `*out_n` to the number of elements
written.

| Generator | Signature |
|---|---|
| `GenerateSum(T)` | `T sum_T(T *arr, size_t n)` |
| `GenerateMap(T)` | `void map_T(T *arr, size_t n, T *out, T (*f)(T))` |
| `GenerateReduce(T)` | `T reduce_T(T *arr, size_t n, T init, T (*f)(T, T))` |
| `GenerateFilter(T)` | `void filter_T(T *arr, size_t n, T *out, size_t *out_n, bool (*pred)(T))` |

Each generator publishes once per element type; repeating a call, from the same
or another comptime function or input file, does nothing.

The function name suffix is derived from the element type's canonical C name
(`int`, `ulong`, `double`, etc.) or its user-defined type name for struct/enum
types.

### Reflection helpers

| Task | API |
|------|-----|
| Iterate all struct/union members | `ForeachMember(ty, var, body)` |
| Nested-field byte offset | `OffsetofChain(ty, "field", ...)` |
| Generate typed sum/map/reduce/filter | `GenerateSum(T)`, `GenerateMap(T)`, `GenerateReduce(T)`, `GenerateFilter(T)` |
