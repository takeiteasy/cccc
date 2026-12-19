# Embedding the core

Link the compiler and VM into a host program, compile C source at run time, and call it.

## Example

`examples/embed/` is a host program that compiles `script.c`, registers a host function and calls guest functions by name:

```c
#include "cccc.h"

VirtualMachine *vm = cc_new(0);
cc_register_cfunc(vm, "log_score", (void *)log_score, 2, 0);
cc_compile_file(vm, "script.c");               // 0, or -1 on any error

CcArgs a = {.ints = {(long long)"ann"}, .nints = 1, .flts = {80.0}, .nflts = 1};
cc_call(vm, "add_score", &a, NULL, NULL);      // guest add_score("ann", 80.0)

double avg;
cc_call(vm, "average", NULL, NULL, &avg);
cc_free(vm);
```

## Build

`./cccc build build.c core_lib` (or `make lib`) builds the core as a static library with no `src/cccc` headers on its include path. Link it with libffi, the std table archive and `-pthread` (`-lm` on Linux). `./cccc build build.c embed_example` does all of that for the example.

Include `cccc.h` only; it holds the public API and keeps `VirtualMachine` opaque.

## API

| Call | Does |
|---|---|
| `cc_new(flags)` / `cc_free(vm)` | Make and free a VM |
| `cc_compile_file` / `cc_compile_string` | Compile into the VM; -1 on any error, fatal ones included |
| `cc_print_all_errors` | Print the collected diagnostics |
| `cc_register_cfunc` | Make a host function callable from guest code |
| `cc_run(vm, argc, argv)` | Run `main` and the program's constructors and destructors |
| `cc_call(vm, name, args, &ret, &fret)` | Call a function by name; -1 when it is missing or faults |

`cc_call` takes up to 8 integer and 8 floating arguments in registers, and further words in `CcArgs.stack`. The first call runs the constructors; destructors and `atexit` handlers run only through `cc_run`.

## What the core leaves out

The comptime engine, test mode, debugger UI, REPL, `--watch` and `cccc build` live in `src/cccc/` and are not in the library.
