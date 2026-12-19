# Getting started

Install `cccc`, build a C file, and pick a command.

## Install

Download a release build from [github.com/takeiteasy/cccc/releases](https://github.com/takeiteasy/cccc/releases), or build from source (needs a C compiler, `make` and libffi):

```sh
git clone --recurse-submodules https://github.com/takeiteasy/cccc
cd cccc && make        # produces ./cccc
```

Supported: macOS (aarch64) and Linux (aarch64, x86_64). See [install.md](install.md) for optional dependencies.

## Build and run a file

`cccc file.c` is a `cc` drop-in: it builds a native executable with the host compiler (`./a.out`, or `-o`). `cccc run file.c` compiles to bytecode and runs `main()` on the built-in VM; the process exit code is `main`'s return value.

```c
#include <stdio.h>
int main(void) { puts("hello"); return 0; }
```

```sh
./cccc run hello.c            # hello, on the VM
./cccc hello.c && ./a.out     # hello, native
```

## Commands

| Command | What happens |
|---|---|
| `cccc file.c` | Build a native executable with `cc` ([native.md](native.md)); what a bare `cccc` does is configurable ([config.md](config.md#default-command)) |
| `cccc compile file.c` | The same build, named: always builds, whatever the config sets |
| `cccc run file.c` | Run `main()` on the VM |
| `cccc debug file.c` | Run under the debugger ([debugger.md](debugger.md)) |
| `cccc build file.c` | Run the `@build` recipes, or a build script's `main` ([build.md](build.md)) |
| `cccc repl` | Interactive prompt ([repl.md](repl.md)) |

All of them work on the same file: tests, build recipes and `main()` live side by side.

`--testing` is a flag, not a command: `cccc --testing file.c` runs the `[[cccc::test]]` functions ([testing.md](testing.md)), and next to a compile, `run`, `debug` or `build` it runs them first (`cccc --testing file.c -o app` builds only if the tests pass). [cli.md](cli.md) lists every option.

## Compile-time code

A function marked `[[cccc::comptime]]` is ordinary C that runs *while compiling*. Call sites can be rewritten, and whole declarations generated. See [macros.md](macros.md).

## Next

| To... | Read |
|---|---|
| Write tests | [testing.md](testing.md) |
| Replace `make` for your project | [build.md](build.md) |
| Every command and option | [cli.md](cli.md) |
| Explore interactively | [repl.md](repl.md), [debugger.md](debugger.md) |
| Set defaults per project | [config.md](config.md) |
