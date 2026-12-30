# Comptime Capabilities

Comptime code can call a safe subset of libc by default. Anything that touches files, processes, the environment, shared libraries or threads needs an explicit `--comptime-allow` on the command line. Running the compiled program is never restricted.

```sh
cccc run prog.c                          # string, math, ctype, snprintf, malloc, printf
cccc run --comptime-allow=fs prog.c      # + files and directories
cccc run --comptime-allow=fs,process prog.c # + commands, environment, exit handlers
cccc run --comptime-allow=all prog.c     # everything the VM registers
```

## Classes

| Class | Grants | Examples |
|---|---|---|
| *(safe, always on)* | Pure computation and existing streams | `strlen`, `memcpy`, `sqrt`, `isalpha`, `snprintf`, `malloc`, `qsort`, `time`, `printf`, `puts`, `exit` |
| `fs` | Files, directories and stdin | `fopen`, `freopen`, `remove`, `rename`, `tmpfile`, `getchar`, `open`, `read`, `stat`, `opendir`, `getcwd`, compiling a [driver](driver.md) unit |
| `process` | Commands, the environment and exit handlers | `system`, `getenv`, `atexit`, `at_quick_exit`, `popen`, `posix_spawn`, `waitpid`, `setenv`, `getpid`, `sleep`, [`RunVM`, `RunNative`, `Spawn`](driver.md) |
| `dlopen` | Loading shared libraries | `dlopen`, `dlsym` |
| `thread` | Threads and locks | `thrd_create`, `mtx_lock` |
| `all` | Every class, plus functions no class lists | |

`--comptime-allow` takes a comma-separated list and can be repeated. An unknown class is an error. A program that [embeds cccc](embedding.md#comptime) calls `cc_comptime_allow(vm, "fs,process")` instead.

## When a call is denied

Compilation stops at the first denied call and names the function and the flag that allows it:

```
error: comptime call to 'fopen' denied (class fs); pass --comptime-allow=fs
```

A host global the program declares as `extern` is checked by name like a function: `stdin`, `stdout` and `stderr` are safe.

A function that no class lists (for example one bound from a shared library with `extern`, or an `asm` statement under `-fasm-passthru`) is denied until `--comptime-allow=all`.

## Example: reading host state at comptime

```c
#pragma cccc comptime begin
#include <locale.h>
#pragma cccc comptime end

[[cccc::comptime]]
int decimal_point_width(void) {
    struct lconv *lc = localeconv();
    return (int)strlen(lc->decimal_point);
}
```

`localeconv` is safe, so this needs no flag; reading a file with `fopen` needs `cccc run --comptime-allow=fs prog.c`. A `[[cccc::comptime]]` attribute, a source comment or a `[[cccc::test(flags=...)]]` string cannot grant access, so a cloned project cannot widen its own permissions.

## Threads

With `--comptime-allow=thread`, a thread that comptime code starts is comptime code too: the classes apply to its calls. Comptime code that waits for its threads works as in any C program:

```c
[[cccc::comptime]]
int work(void *arg) {
    (void)arg;
    return 42;
}

[[cccc::comptime]]
Node *sum_in_thread(void) {
    thrd_t t;
    int    r;
    thrd_create(&t, work, NULL);
    thrd_join(t, &r);
    return MakeIntLiteral(r);
}
```

| Event | What happens |
|---|---|
| The comptime call returns | Its threads end, detached ones included, as returning from `main` ends a program's threads. A thread that spins or waits forever never holds up the build. |
| A comptime thread hits a compile error or a fault | The whole comptime call fails with that error, as if the comptime code itself had hit it. |
| A program thread runs while comptime code waits (`--watch` or a debugger `reload` of a running program) | It stays program code, with no comptime restrictions. |

A thread ended this way stops where it is: a lock it holds stays locked, and a handle to it can no longer be joined.

## Recording grants in a config

A project can list the classes it needs in its `.cccc.toml` instead of repeating them on every command:

```toml
comptime-allow = ["fs", "process"]
```

cccc applies the line only after you approve it (`cccc --trust`, or `y` at the prompt), and prints what it grants. A line in your own user config applies without approval. See [config.md](config.md).

## Combining with the FFI flags

At comptime a call must pass both the comptime classes and `--ffi-allow` / `--ffi-deny` / `-fno-ffi`. The FFI flags can only narrow what a class grants.

The memory checks that bound what comptime code can touch are in [comptime-limits.md](comptime-limits.md). The policy is accident prevention, not isolation: compile untrusted code with `--sandbox` ([security.md](security.md)).
