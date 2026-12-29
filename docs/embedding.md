# Embedding the core

Link the compiler and VM into a host program, compile C source at run time, and call it.

## Example

`examples/embed_main.c` is a host program that compiles `embed_script.c`, registers a host function and calls guest functions by name:

```c
#include "cccc.h"

VirtualMachine *vm = cc_new(0);
cc_register_cfunc(vm, "log_score", (void *)log_score, 2, 0);
cc_compile_file(vm, "embed_script.c");               // 0, or -1 on any error

CcArgs a = {.ints = {(long long)"ann"}, .nints = 1, .flts = {80.0}, .nflts = 1};
cc_call(vm, "add_score", &a, NULL, NULL);      // guest add_score("ann", 80.0)

double avg;
cc_call(vm, "average", NULL, NULL, &avg);
cc_free(vm);
```

## Build

`./cccc build build.c core_lib` (or `make lib`) builds the core as a static library with no `src/cccc` headers on its include path. Link it with libffi, the std table archive and `-pthread` (`-lm` on Linux). `./cccc build build.c embed_example` does all of that for the example.

Include `cccc.h` only, with `-Isrc/core` on the include path. It holds the public API and keeps `VirtualMachine` opaque.

## API

| Call | Does |
|---|---|
| `cc_new(flags)` / `cc_free(vm)` | Make and free a VM |
| `cc_compile_file` / `cc_compile_string` | Compile into the VM; -1 on any error, fatal ones included |
| `cc_print_all_errors` | Print the collected diagnostics |
| `cc_register_cfunc` | Make a host function callable from guest code |
| `cc_run(vm, argc, argv)` | Run `main` and the program's constructors and destructors; -1 when any part of the program faults, threads and `atexit` handlers included |
| `cc_call(vm, name, args, &ret, &fret)` | Call a function by name; -1 when it is missing or faults |

`cc_call` takes up to 8 integer and 8 floating arguments in registers, and further words in `CcArgs.stack`. The first call runs the constructors; destructors and `atexit` handlers run only through `cc_run`. Globals and thread-locals keep their values from call to call; `cc_run` resets thread-locals only.

## Minimal library

For a host that only needs to compile and run C (a game, say), `make lib MINIMAL=1` (or `./cccc build build.c core_lib_minimal`) builds `libcccc_core_min.a` without:

| Left out | Effect in the host |
|---|---|
| Serializer and native backend | No lowered C, native builds or `-fasm-passthru`; the last reports an error |
| VM safety detectors | `cc_new` returns NULL for a safety flag (`CCCC_BOUNDS_CHECKS`, ...) and prints why; `#pragma cccc config(bounds)` is an error |
| Debugger engine | `cc_new(CCCC_ENABLE_DEBUGGER)` returns NULL and prints why |
| libbacktrace | Host crashes print no symbolised trace |

Link it the same way as the full library. It has about 23% less code (1.37 MB against 1.79 MB of text at `-O0`). `./cccc build build.c embed_example` links the example against it, and the `cccc` binary always uses the full library.

## What the core leaves out

The comptime engine, test mode, debugger UI, REPL, `--watch` and `cccc build` live in `src/cccc/` and are not in the library.
