# Stack Safety

Canaries, dangling pointers, stack use and control-flow integrity. All of them are checked when a function returns or when a pointer is used.

## Stack canaries

`--safety=stack-canaries` places a guard word below each frame's saved registers and checks it as the function returns.

```c
void f(void) {
    char buf[8];
    memset(buf, 'A', 64);    // STACK OVERFLOW DETECTED when f returns
}
```

The overrun is reported at the return, not at the write. `--safety=random-canaries` picks a new guard value for each run, so a program cannot hard-code it.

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

## Stack use

`--safety=stack` warns when stack use passes 75% of the stack. `--safety=stack-errors` makes the warning an error.

## Control-flow integrity

`--safety=cfi` records each function's return address on entry and compares it as the function leaves.

```c
void f(void) {
    long long *fp = __builtin_frame_address(0);
    fp[1] = 1;    // overwrites the return address
}                 // CFI VIOLATION
```

It covers every function compiled with it, which is all of them under `-3`. Tail calls, `longjmp` and callbacks from host libraries need no special handling.
