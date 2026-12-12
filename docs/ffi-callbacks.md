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

The same program compiled with `-c=native` passes `add` directly and behaves
the same.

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

A callback runs on the thread that made the host call, while that call is in
progress: `qsort`-style comparators, visitors and event handlers called before
the library function returns.

| The host calls the callback | Result |
|---|---|
| During the call, on the same thread | Runs |
| After storing it, from a later call on the same thread | Runs |
| From a thread of its own | `error: ... was called back from outside the running program`, then abort |
| After `main` has returned (the library's own `atexit` handler) | `error: ... was called back after the program ended`, then abort |

A runtime error inside the callback (a division by zero, a failed check) is
reported and ends the program, as it would outside a callback. `longjmp` out
of a callback works.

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
indefinitely. A callback outliving its program reports an error instead of
running freed code. Memory grows with the distinct function and callback type
pairs a program passes, about 200 bytes each[^lifetime].

## Limitations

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
