# Embedding the core

Link the compiler and VM into a host program, compile C source at run time, and call it. The source needs no `main`, and more can be added while the program lives.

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

For a host that loads libraries at run time, such as another language's foreign-function interface, `make shared` (or `./cccc build build.c core_lib_shared`) builds `libcccc_core.dylib` or `libcccc_core.so`. It needs no other library of cccc's and exports only what `cccc.h` declares. Source with [comptime code](#comptime) needs one more library.

Include `cccc.h` only, with `-Isrc/core` on the include path. It holds the public API and keeps `VirtualMachine` opaque.

## API

| Call | Does |
|---|---|
| `cc_new(flags)` / `cc_free(vm)` | Make and free a VM |
| `cc_compile_file` / `cc_compile_string` | Compile into the VM, or add to what it holds; -1 on any error, fatal ones included |
| `cc_get_diagnostic(vm, i, &d)` / `cc_diagnostic_count` | Read the errors and warnings of the last compile |
| `cc_print_all_errors` | Print them to stderr |
| `cc_fault_message(vm)` | The report of the last fault, or `""` |
| `cc_register_cfunc` | Make a host function callable from guest code |
| `cc_link_library(vm, name)` | Let the source use a shared library; see [Libraries](#libraries) |
| `cc_include` / `cc_include_after` | Add a header directory, before or after all others |
| `cc_run(vm, argc, argv)` | Run `main` and the program's constructors and destructors; -1 when there is no `main` or any part of the program faults, threads and `atexit` handlers included |
| `cc_call(vm, name, args, &ret, &fret)` | Call a function by name; -1 when it is missing or faults, `CC_CALL_EXITED` when it ends the program |
| `cc_enable_comptime()` | Let programs use [comptime code](#comptime); false without the engine |
| `cc_comptime_allow(vm, "fs")` | Let comptime code do more than compute |
| `cc_interrupt(vm)` | Stop the running call from a signal handler or another thread; see [Interrupts](#interrupts) |
| `cc_set_native_output` / `cc_write_native_c` / `cc_native_flag` | Write the program as C for another compiler; see [Native code](#native-code) |
| `cc_set_exit_ends_process(vm, true)` | Let `exit` and `abort` in guest code end the host |

`cc_call` takes up to 8 integer and 8 floating arguments in registers, and further words in `CcArgs.stack`. The first call runs the constructors, and the first one after a later compile the new ones; destructors and `atexit` handlers run only through `cc_run`. Globals and thread-locals keep their values from call to call; `cc_run` resets thread-locals only.

## Adding code

Compile again into the same VM to add to the program:

```c
cc_compile_string(vm, "a.c", "int rate = 3;\nint pay(int h) { return h * rate; }");
cc_call(vm, "pay", &hours, &ret, NULL);

cc_compile_string(vm, "b.c", "int twice(int h) { return pay(h) * 2; }");   // sees a.c
cc_compile_string(vm, "c.c", "int pay(int h) { return h * rate + 1; }");   // replaces pay
cc_call(vm, "twice", &hours, &ret, NULL);                                  // uses the new pay
```

| Later source | Result |
|---|---|
| Uses a type, macro, function or variable of an earlier one | Works, `static` ones included: all share one file scope |
| Defines a function again | Replaces it for all callers and function pointers |
| Defines a function again with another signature | Error |
| Calls a function that nothing defines yet | Error, also in the first compile |
| Has an error | -1, and the program stays as it was: functions, variables and macros |
| Has an expression at file scope | Error |
| Adds a thread-local variable while guest threads run | Error |

Variables keep their values. Functions registered with `cc_register_cfunc` between compiles are visible to the next one.

A *first* compile that fails leaves the VM unusable. Compile an empty string first when the source may be wrong, as in an interactive host.

## Interrupts

`cc_interrupt` stops guest code at its next instruction. A handler decides whether it goes on:

```c
static int ask(VirtualMachine *vm, void *user) {
    return !user_wants_to_continue();              // 0 goes on, anything else ends the call
}

cc_set_interrupt_handler(vm, ask, NULL);
cc_interrupt_on_signal(SIGINT);                    // Ctrl-C calls cc_interrupt
if (cc_call(vm, "work", NULL, &ret, NULL) == CC_CALL_INTERRUPTED)
    puts("stopped");
```

| | |
|---|---|
| Without a handler | The call ends |
| After an end | Globals keep their values and the VM takes further calls. `cc_run` returns 130 |
| In the handler | All guest threads are paused. `cc_call` and `cc_compile_string` work on the same VM |
| Nested calls | Only the innermost call ends |
| In a host or library function | The guest code stops when the function returns. A signal wakes one that returns on `EINTR` |
| No call running | Nothing happens. A signal keeps the action it had |

`cc_interrupt_on_signal` keeps the handler that was there and runs it too. The signal must arrive at the thread that made the call.

## Libraries

Link a library, and what the source declares and does not define is the library's. Its functions need no `cc_register_cfunc`:

```c
cc_library_dir(vm, "/opt/homebrew/lib");
cc_include_after(vm, "/opt/homebrew/include");
if (cc_link_library(vm, "SDL3") != 0)              // libSDL3.dylib or libSDL3.so
    return 1;
cc_compile_string(vm, "v.c", "#include <SDL3/SDL.h>\n"
                             "int version(void) { return SDL_GetVersion(); }");
```

| | |
|---|---|
| Name | `SDL3`, a file name such as `libSDL3.so.0`, or a path |
| Search | The `cc_library_dir` directories in order, then the system's own places. On Linux `libSDL3.so.0` serves when there is no `libSDL3.so` |
| In the source | `#pragma cccc link("SDL3")` does the same. A library that does not load is a compile error |
| Calls | Structs by value, variadic functions and callbacks work as [with `-l`](ffi.md#by-value-structs) |
| Not from a library | The C library's own functions, which a library also brings: include their header |
| Same name in the program | The program's own function wins |

`cc_include_after` is for a system's directory, such as the one of the macOS SDK: cccc's own `<stdio.h>` and other [standard headers](headers.md) stay in use.

## Declarations

A host can read what the source and its headers declare, for example to make bindings:

```c
cc_compile_string(vm, "b.c", "#include <SDL3/SDL.h>");
CcDeclaration d;
for (int i = 0; cc_get_declaration(vm, i, &d); i++)
    if (d.kind == CC_DECLARATION_FUNCTION && !d.is_static)
        printf("%s, from %s:%d\n", d.name, d.file, d.line);
```

| Call | Gives |
|---|---|
| `cc_declaration_count(vm)` | How many there are. Each compile changes it |
| `cc_get_declaration(vm, i, &d)` | A function, variable, typedef, tag, enumerator or macro, with its file, line and type |
| `cc_get_type(vm, type, &info)` | Kind, size, signedness, and what it points to or returns |
| `cc_get_member(vm, type, i, &m)` | A struct member with its offset, or a parameter |

A function that [comptime code](#comptime) makes has the file and line of the call that made it. A macro has a value when it is a string, or a constant expression of numbers, types and enumerators. Any other, or one with a pragma or `__COUNTER__`, has a `NULL` type. Strings and types last until `cc_free`.

## Heap checks

`CCCC_BOUNDS_CHECKS` and `CCCC_UAF_DETECTION` see only memory from the [VM heap](vm-heap.md), which `cc_new` does not turn on by itself: use `cc_new(CCCC_POINTER_CHECKS | CCCC_VM_HEAP)`. Memory that guest code allocates from it can be freed only by guest code.

## Calls from host functions

A host function that guest code calls can use `cc_call`, `cc_compile_string` and `cc_compile_file` on the same VM, to any depth:

```c
static long long host_twice(long long n) {       // registered with cc_register_cfunc
    CcArgs a = {.ints = {n}, .nints = 1};
    long long r;
    return cc_call(vm, "twice", &a, &r, NULL) == 0 ? r : -1;
}
```

How the inner call ends concerns only the host function: after a fault or an `exit` it gets -1 or `CC_CALL_EXITED`, and the guest code that called it goes on when it returns.

| In the inner call | Result |
|---|---|
| `longjmp` to a frame of the outer call | A fault: it would skip the host's frames |
| `pthread_exit` | Ends the whole thread, the outer call too |
| `exit` on another guest thread | Ends the whole run, not only the inner call |
| `cc_run`, called by the host function | -1; it would restart the program that is running |

## Errors

A compile reports nothing by itself. Read what it found:

```c
if (cc_compile_string(vm, "score.c", source) != 0) {
    CcDiagnostic d;
    for (int i = 0; cc_get_diagnostic(vm, i, &d); i++)
        printf("%s:%d:%d: %s\n", d.file ? d.file : "?", d.line, d.column, d.message);
}
```

`severity` is 0 for an error and 1 for a warning. An error without a position has a `NULL` file and line 0. After a failed first compile, `cc_call`, `cc_run` and further compiles return -1: free the VM and make a new one. A later compile that fails [changes nothing](#adding-code).

When `cc_call` or `cc_run` returns -1 because the guest code faulted, `cc_fault_message` has the report, such as a division by zero. It lasts until the next run or call.[^reports]

### Bad pointers

A crash in a VM made with `cc_new` is a fault too, with the address and the line in the report, unless it can leave a lock held:

| `SIGSEGV`, `SIGBUS`, `SIGFPE` or `SIGILL` in | Result |
|---|---|
| Guest code | A fault: `cc_call` and `cc_run` return -1, and the VM takes further calls |
| A string or memory function, such as `strlen` or `memcpy` | The same |
| Any other library function, such as `printf` | A line on stderr names the function and the source line, and the process ends |
| A host function, or the host itself | The host's own signal handler, or the end of the process |

The first `cc_call` or `cc_run` of the process, or the first compile that runs [comptime code](#comptime), installs handlers for these signals, and they stay. They pass on what is not the guest's to the handlers that were there before.[^handlers] A handler that the host installs later replaces them: guest crashes then go to it.

The guest's own `signal(SIGSEGV, f)` comes first for crashes in guest code.

## Guest code that exits

`exit` in guest code ends the running `cc_call` or `cc_run`, not the host:

| Guest calls | `cc_call` | `cc_run` |
|---|---|---|
| `exit(n)` | `CC_CALL_EXITED`, `ret` is `n` | Runs `atexit` handlers and destructors, returns `n` |
| `_exit(n)` of `<unistd.h>` | As `_Exit(n)` | As `_Exit(n)` |
| `quick_exit(n)` | `CC_CALL_EXITED`, `ret` is `n` | Runs `at_quick_exit` handlers, returns `n` |
| `_Exit(n)` | `CC_CALL_EXITED`, `ret` is `n` | Returns `n` |
| `abort()`, a failed `assert` | `CC_CALL_EXITED`, `ret` is 134 | Returns 134 |

After a `cc_call` that exits, globals keep their values, handlers stay registered, and the VM takes further calls.

On a thread the guest code started, `exit` ends that thread and the running call.[^exit-thread] Between calls it ends only the thread.

## Comptime

The core has no comptime engine. Without it, `[[cccc::comptime]]`, `#pragma cccc comptime` and headers such as `<cccc/derive.h>` are errors that say so. To use them, link the engine and turn it on before `cc_new`:

```c
cc_enable_comptime();                    // false when the engine is not linked
VirtualMachine *vm = cc_new(0);
cc_compile_string(vm, "p.c",
    "#include <cccc/derive/equality.h>\n"
    "@equals typedef struct { int x, y; } Point;\n"
    "int same(Point *a, Point *b) { return *a == *b; }");
```

| Library | Command | In `build.c` |
|---|---|---|
| `libcccc_comptime.a`, linked before the core | `make comptime` | `comptime_lib` |
| The shared library with the engine inside | `make shared COMPTIME=1` | `core_lib_shared_comptime` |

The engine needs the full core, not the [minimal library](#minimal-library). It is on for every VM made after the call, and those VMs know all standard functions from the start, also without their headers. A function of the host with the same name replaces the standard one; a [library's](#libraries) does not.

Later sources see the comptime functions and variables of earlier ones. A source with an error leaves none behind.

Comptime code runs in the host's process while `cc_compile_string` runs:

| Comptime code | Result |
|---|---|
| Calls a function outside the [safe set](comptime-policy.md), such as `fopen` | A compile error, unless `cc_comptime_allow(vm, "fs")` allows its class |
| Calls `exit` or `abort` | A compile error |
| Uses a [bad pointer](#bad-pointers) | A compile error where a call would have a fault; otherwise the process ends |
| Runs when `cc_interrupt` is called | A compile error, unless the [handler](#interrupts) lets it go on |

## Native code

A host can write a program as plain C and build it with the system's C compiler:

```c
VirtualMachine *vm = cc_new(0);
cc_set_native_output(vm);                 // before the source
cc_compile_string(vm, "app.c", source);
cc_write_native_c(vm, "app.gen.c");       // GNU C11, comptime code expanded
for (int i = 0; cc_native_flag(vm, i); i++)
    puts(cc_native_flag(vm, i));          // -fwrapv, -I..., -l...
```

| | |
|---|---|
| Sources | One for each VM. A second one is an error |
| `cc_call`, `cc_run` | Return -1: this VM only compiles |
| Flags | What gives the C [the VM's meaning](native-differences.md), the `cc_include` directories, and the libraries of `#pragma cccc link`. Those of `cc_link_library` are the host's to add |
| Headers | The output includes the system's own, so its compiler must find them |
| Division by zero | Prints a report and calls `exit(255)`. Define `__CCCC_DIV_BY_ZERO` as the name of a `void f(int mod, long long value)` to have that called first |

`cccc file.c` does all of this in one step; see [native.md](native.md).

## Minimal library

For a host that only needs to compile and run C (a game, say), `make lib MINIMAL=1` (or `./cccc build build.c core_lib_minimal`) builds `libcccc_core_min.a` without:

| Left out | Effect in the host |
|---|---|
| Serializer and native backend | No lowered C, native builds or `-fasm-passthru`; the last reports an error. `cc_write_native_c` returns -1 |
| VM safety detectors | `cc_new` returns NULL for a safety flag (`CCCC_BOUNDS_CHECKS`, ...) and prints why; `#pragma cccc config(bounds)` is an error |
| Debugger engine | `cc_new(CCCC_ENABLE_DEBUGGER)` returns NULL and prints why |
| libbacktrace | Host crashes print no symbolised trace |

Link it the same way as the full library. It has about 23% less code (1.37 MB against 1.79 MB of text at `-O0`). `./cccc build build.c embed_example` links the example against it, and the `cccc` binary always uses the full library.

## What the core leaves out

Test mode, debugger UI, REPL, `--watch` and `cccc build` live in `src/cccc/` and are not in the library. The [comptime engine](#comptime) is a library of its own.

[^reports]: Leaks (`CCCC_MEMORY_LEAK_DETECT`) are listed on stdout when the VM is freed. Data races and lock-order reports (`CCCC_THREAD_SAFETY`) go to stderr, as they do not end the run.
[^handlers]: They run on the thread's alternate signal stack if the host gave it one.
[^exit-thread]: The host's thread stops at its next instruction. If it is blocked in a library function, such as `mtx_lock`, it stops when that returns. Other guest threads go on.
