# Stack Safety

Canaries and dangling pointers. Both are checked when a function returns or when a pointer is used.

## Stack canaries

`--safety=stack-canaries` places a guard word below each frame's saved registers. As the function returns, it checks the guard word, the saved frame pointer and the return address.

```c
void f(void) {
    char buf[8];
    memset(buf, 'A', 64);    // STACK OVERFLOW DETECTED when f returns
}
```

The overrun is reported at the return, not at the write.

The report says what was overwritten. For `int a[4]` with nothing between it and the guard word:

| Write | Hits | Report |
|---|---|---|
| `a[6]`, `a[7]` | The guard word | `Stack canary corrupted!` |
| `a[8]`, `a[9]` | The saved frame pointer | `Saved frame pointer overwritten!` |
| `a[10]`, `a[11]` | The return address | `Return address overwritten!` |

Tail calls, `longjmp` and callbacks from host libraries need no special handling.

## Dangling pointers

`--safety=dangling` reports a dereference of a pointer to a local whose frame has returned or whose block has ended.

```c
int *leak(void) {
    int local = 1;
    return &local;
}
int main(void) {
    return *leak();    // DANGLING STACK POINTER
}
```

```c
int main(void) {
    int *p;
    {
        int x = 41;
        p = &x;
    }
    return *p;         // DANGLING STACK POINTER
}
```

A pointer to a local that may outlive its scope is tagged with the scope's epoch: the frame's, or the block's when the block declares the local. The check fails when that epoch is no longer live, even after a deeper call has reused the same stack addresses. Interior pointers into an array or struct are tracked through the ranges the scope registers. Arguments, compound literals, returned structs and other memory a running function uses are marked as in use, so an old tag at the same address is not reported. A dangling pointer that happens to point into such memory, or into a tracked local of a running function, is missed. Each thread has its own epochs; a pointer passed to another thread is not tracked.

A block ends the epoch of its locals at its closing brace, and a loop or `switch` ends those of the blocks inside it when it exits, so leaving with `break` or `continue` is caught. A `goto`, including a computed `goto *p`, ends the epochs of the blocks it leaves, so a pointer saved in them is reported after the jump.
