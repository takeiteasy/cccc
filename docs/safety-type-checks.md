# Type and Initialisation Checks

## Effective types

`--safety=types` reports reading memory as a different type than the last store wrote. It tracks heap and global memory byte by byte.

```c
int *p = malloc(sizeof *p);
*p = 1;
float f = *(float *)p;    // TYPE MISMATCH DETECTED
```

| Rule | Detail |
|---|---|
| `char` and `void *` | Any object can be read through them; a `char` store clears the type of the bytes |
| Pointers | Pointer reads and writes are not checked for pointee type |
| Unions | Access through union members is never checked or stamped. Taking the address of a member, or using an array member, ends the checks for that union until its memory is freed |
| Copies | `memcpy`, `memmove` and `realloc` carry the types across; `memset` clears them |
| Host calls | A call into a host library that receives a pointer clears the types it can reach, so the checks are conservative around libc |
| Stack | Locals are not tracked |

## Uninitialised reads

`--safety=uninit` reports reading a local before it is written. Dropping its value, `(void)x;`, is not a read.

```c
int x;
return x + 1;    // UNINITIALIZED VARIABLE READ
```

| Rule | Detail |
|---|---|
| Tracked | Scalar locals whose address is never taken |
| Not tracked | Locals whose address is taken, locals written through a pointer, and heap memory (use `poison`) |
| Parameters | Initialised on entry |
| New frames | A call starts with every slot unwritten, so a callee's local never inherits a returned frame's mark |
| Loops | A variable declared inside a loop keeps its mark between iterations |
