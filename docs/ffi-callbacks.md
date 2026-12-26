# FFI Callbacks

A function from a `-l` library or `dlsym` can take one of your functions as a
callback. Pass it as you would in C; cccc hands the host a real function
pointer that runs your function in the VM.

```c
int apply(int (*f)(int, int), int a, int b); // from -l mylib

static int add(int a, int b) { return a + b; }

int main(void) {
    return apply(add, 40, 2); // 42
}
```

A native build of the same program passes `add` directly and behaves the
same.

## What can be passed

Any argument whose type is a pointer to a prototyped function is translated,
including one passed through `...`:

| Value passed | The host receives |
|---|---|
| A function you define | A callback that runs it in the VM |
| A host function (`abs`, a `dlsym` result) | That function's own address |
| `NULL` | `NULL` |

Passing the same function again, from any call, gives the host the same
pointer, so a library can compare or unregister it.

## Supported callback types

The callback's prototype can take and return integers, pointers, `float` and
`double`, any number of each, and it can return `void`.

A guest function whose prototype takes or returns anything else cannot be
passed; the call fails with an error such as:

```
error: a guest function cannot be passed to 'apply': its callback type takes or returns a struct by value, which a host callback cannot carry
```

| Not supported | |
|---|---|
| Structs and unions by value | argument or return |
| `long double`, `_Float16`, `__int128`, `_Complex` | argument or return |
| A variadic callback type (`int (*)(int, ...)`) | |

`NULL` and host functions still pass for these types.

## When the host calls back

A library can call back at any time while the program runs: during the call
that received the callback, from a later call, or from a thread of its own.

| The host calls the callback | Result |
|---|---|
| During a call, on the same thread | Runs on that thread |
| From a thread of its own (a worker, an event loop) | Runs on that thread |
| After the program ended, from a thread of its own (a timer still ticking) | The thread waits forever; the process exits with the program's status |
| After the program ended, from the program's own thread (the library's `atexit` handler) | `error: ... was called back after the program ended`, then abort |

A library thread runs your function as a thread of the program, with its own
thread-local variables, and waits its turn with your other threads. When the
library's thread exits, the `tss_create` destructors of the values it set
run on it. It runs
while your program is inside a call to a `-l` or `dlsym` library, or waiting
in one of the calls [that let other threads run](threading.md#the-global-lock)[^gil].
So a library that starts a worker and waits for it inside one call works:

```c
fire_on_thread(note); // the library's thread calls note, then is joined
```

When the program ends while a library thread is still in a callback, cccc
waits up to 200 ms for it to return. A callback still running after that (in
a library call that never returns, on a lock the program held, or in a loop)
is given up on: its thread stops before running any more of your code and
waits forever, and the program exits with its own status[^blocked].

A runtime error inside the callback (a division by zero, a failed check) is
reported and [ends the program](safety.md#where-an-error-ends-the-program), as
it would outside a callback. The library call finishes first, without calling
back again. On a library's own thread the program ends at once, and the
library's `atexit` handlers do not run. `longjmp` out
of a callback works on the thread that made the host call.

## Callbacks the host hands back

A callback the host returns or stores can be called again from your code:

```c
set_handler(add);
int (*h)(int, int) = get_handler(); // from -l mylib
h(40, 2);                           // runs add: 42
```

A host function whose return type is a function pointer gives back the
function you passed, so `get_handler() == add` holds. A pointer read from
memory the host filled (a struct field) is callable, but compares unequal
to the original[^handback].

## Lifetime

Each function you pass gets one callback per callback type, made on first
use and kept for the rest of the process, so a host library may hold it
indefinitely. A callback outliving its program never runs freed code: it
stops its thread, or reports an error as the table above shows. Memory grows with the distinct function and callback type
pairs a program passes, about 200 bytes each[^lifetime].

## Limitations

- A library thread cannot call back while compile-time code runs: that
  reports `error: ... was called back from another thread while compile-time
  code ran`, then aborts.
- A library thread's `tss_create` destructors are skipped when it exits
  while the program is in `exit()` or running compile-time code, or while
  a callback on another thread waits for it in a library call.
- A function pointer reaches the host as a callback only when the argument's
  own type is a function pointer. One converted to `void *`, or stored in a
  struct or array that the host reads, arrives as a VM address and crashes
  when called. `-Wignored-features` (part of `-Wall`) warns when a function
  converted to another type is passed straight to a `-l` library function;
  a struct field or a call through a `dlsym` pointer is not checked.

[^handback]: The host holds a callback's own address. Only a typed return
    is translated back to your function; memory the host writes is not.

[^lifetime]: A program that embeds cccc and creates several VMs gets
    separate callbacks for each, kept after the VM is destroyed.

[^blocked]: Its thread-local storage and stack are kept, because the
    blocked call may still be using them.

[^gil]: Only one thread runs your program's code at a time. Once a program has
    passed a callback, each call into a `-l` or `dlsym` library lets other
    threads run until it returns.
