# Stack Safety

Canaries, dangling pointers, stack instrumentation and control-flow integrity. All of them are checked when a function returns or when a pointer is used.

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

`--safety=dangling` reports a dereference of a pointer into a frame that has already returned.

```c
int *leak(void) {
    int local = 1;
    return &local;
}
int main(void) {
    return *leak();    // DANGLING STACK POINTER
}
```

A pointer to a local that may outlive the frame is tagged with the frame's epoch. The check fails when that epoch is no longer live, even after a deeper call has reused the same stack addresses. Interior pointers into an array or struct are tracked through the ranges the frame registers. Each thread has its own epochs; a pointer passed to another thread is not tracked.

## Stack instrumentation

`--safety=stack` warns when stack use passes 75% of the stack, and counts reads and writes of locals. `--safety=stack-errors` makes the stack warning an error.

| Limit | Detail |
|---|---|
| Scope tracking | Locals register under their function, so a read after a nested block ends is not reported ([#264](https://github.com/takeiteasy/cccc/issues/264)) |

## Control-flow integrity

`--safety=cfi` records each function's return address on entry and compares it as the function leaves.

```c
void f(void) {
    long long *fp = __builtin_frame_address(0);
    fp[1] = 1;    // overwrites the return address
}                 // CFI VIOLATION
```

It covers every function compiled with it, which is all of them under `-3`. Tail calls, `longjmp` and callbacks from host libraries need no special handling.
