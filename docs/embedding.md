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
| `cc_get_diagnostic(vm, i, &d)` / `cc_diagnostic_count` | Read the errors and warnings of the last compile |
| `cc_print_all_errors` | Print them to stderr |
| `cc_fault_message(vm)` | The report of the last fault, or `""` |
| `cc_register_cfunc` | Make a host function callable from guest code |
| `cc_run(vm, argc, argv)` | Run `main` and the program's constructors and destructors; -1 when any part of the program faults, threads and `atexit` handlers included |
| `cc_call(vm, name, args, &ret, &fret)` | Call a function by name; -1 when it is missing or faults, `CC_CALL_EXITED` when it ends the program |
| `cc_set_exit_ends_process(vm, true)` | Let `exit` and `abort` in guest code end the host |

`cc_call` takes up to 8 integer and 8 floating arguments in registers, and further words in `CcArgs.stack`. The first call runs the constructors; destructors and `atexit` handlers run only through `cc_run`. Globals and thread-locals keep their values from call to call; `cc_run` resets thread-locals only.

## Errors

A compile reports nothing by itself. Read what it found:

```c
if (cc_compile_string(vm, "score.c", source) != 0) {
    CcDiagnostic d;
    for (int i = 0; cc_get_diagnostic(vm, i, &d); i++)
        printf("%s:%d:%d: %s\n", d.file ? d.file : "?", d.line, d.column, d.message);
}
```

`severity` is 0 for an error and 1 for a warning. An error without a position has a `NULL` file and line 0. After a failed compile, `cc_call`, `cc_run` and further compiles return -1: free the VM and make a new one.

When `cc_call` or `cc_run` returns -1 because the guest code faulted, `cc_fault_message` has the report, such as a division by zero. It lasts until the next run or call.[^reports]

## Guest code that exits

`exit` in guest code ends the running `cc_call` or `cc_run`, not the host:

| Guest calls | `cc_call` | `cc_run` |
|---|---|---|
| `exit(n)` | `CC_CALL_EXITED`, `ret` is `n` | Runs `atexit` handlers and destructors, returns `n` |
| `quick_exit(n)` | `CC_CALL_EXITED`, `ret` is `n` | Runs `at_quick_exit` handlers, returns `n` |
| `_Exit(n)` | `CC_CALL_EXITED`, `ret` is `n` | Returns `n` |
| `abort()`, a failed `assert` | `CC_CALL_EXITED`, `ret` is 134 | Returns 134 |

After a `cc_call` that exits, globals keep their values, handlers stay registered, and the VM takes further calls.

On a thread the guest code started, `exit` ends that thread and the running call.[^exit-thread] Between calls it ends only the thread.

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

[^reports]: Leaks (`CCCC_MEMORY_LEAK_DETECT`) are listed on stdout when the VM is freed. Data races and lock-order reports (`CCCC_THREAD_SAFETY`) go to stderr, as they do not end the run.
[^exit-thread]: The host's thread stops at its next instruction. If it is blocked in a library function, such as `mtx_lock`, it stops when that returns. Other guest threads go on.
