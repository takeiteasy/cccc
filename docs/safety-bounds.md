# Bounds and Pointer Checks

Accesses past an object, misaligned accesses and pointer arithmetic that leaves its object.

## Bounds

`--safety=bounds` checks array indexing and pointer arithmetic against the size of the object.

| Object | Checked |
|---|---|
| Heap block | `p + n` and `*p` against the block, through interior pointers; one past the end may be formed but not read |
| Array with a fixed size (local, global, member) | The index against the array's size |

```c
int a[4];
for (int i = 0; i <= 4; i++)
    a[i] = i;      // ARRAY BOUNDS ERROR at i == 4
```

A NULL dereference is also reported.

## Alignment

`--safety=alignment` traps a load or store through an address that is not a multiple of the type's alignment, such as a cast of `char *` to `int *` at an odd offset. A member of a packed struct accessed by name (`p.i`, `q->i`) needs only the alignment the struct gives it; the same member through an `int *` needs that of `int`.

## Provenance

`--safety=provenance` records the object a pointer to a whole object points at (`&a`), and `--safety=arith` checks that arithmetic on that pointer stays inside the object. One past the end is allowed. The record of a local ends when its function returns.

```c
int a[4];
int *p = (int *)&a;
int *q = p + 4;    // one past the end: fine
p = p + 5;         // INVALID POINTER ARITHMETIC
```
