# Using cccc in a Makefile

`tools/cccc-cc` takes a gcc/clang command line and runs `cccc` and the host compiler as needed, so a Makefile can build with `CC=tools/cccc-cc`.

```sh
cd examples
make -f make_Makefile CC=../tools/cccc-cc
./app
```

It needs Python 3.8 or newer. `examples/make_Makefile` builds a two-file project (`make_main.c`, `make_worker.c`) with `-MMD -MP` dependency files.

## Finding cccc and the host compiler

| Needed | Looked up in order |
|---|---|
| `cccc` | `$CCCC`, `../cccc` and `../build/cccc` beside the script, `cccc` on `PATH` |
| Host compiler | `$CCCC_NATIVE_CC`, then `cc`, `clang`, `gcc` on `PATH` |

## What it runs

| Command line | Runs |
|---|---|
| `-c a.c b.c` | `cccc -c` once per file: `a.o`, `b.o`; `-o` needs a single file |
| `-S a.c` | `cccc -S` |
| `-E a.c` | `cccc --emit=preprocessed`, to standard output or `-o` |
| `a.c -o app` | One `cccc` build of `a.c` |
| `a.c b.c -o app` | `cccc -c` per file, then the host compiler links the objects |
| `a.o b.o -lfoo -o app` | The host compiler links; `-lm -pthread` are added if missing |
| `-MM a.c` | The dependency rule on standard output |
| `x.S`, `x.cc`, `-x c++` | The host compiler |
| `--version` | `cccc --version` |
| No input file (`-dumpmachine`, `-print-search-dirs`, `-dM -E -`) | The host compiler, unchanged |

Objects compiled by `cccc` link together and with the host compiler's objects. The driver runs `cccc compile`, so a [default command](config.md#default-command) in a config does not change it.

## Options

| Option | Goes to |
|---|---|
| `-I`, `-D`, `-U`, `-include`, `-w`, `-fms-extensions` | `cccc` |
| `-isystem`, `-iquote`, `-idirafter` | `cccc`, as `-I` |
| `-std=X`, `--std=X`, `-ansi` | `cccc`; `c1x`, `gnu1x`, `iso9899:2011` and similar spellings are mapped |
| `-Wall`, `-Wextra`, `-Werror`, `-W<name>`, `-Wno-<name>`, `-Werror=<name>` | `cccc` when it knows the name (`cccc --list-warnings`); dropped otherwise |
| `-Wl,…`, `-l`, `-L`, `-shared`, `-static`, `-framework X`, objects | The link step; ignored with `-c` |
| `-MD`, `-MMD`, `-MF`, `-MT`, `-MQ`, `-MP`, `-M`, `-MM` | Dependency files, below |
| `-Wp,-MMD,file` | Dependency files |
| `-O2`, `-g`, `-f…`, `-m…`, `-pthread`, `-pedantic`, anything else | The host compiler, after `cccc`'s `--` |

`@file` response files are expanded. `-v` prints each command before it runs.

## Dependency files

`-MD`/`-MMD` write `<output>.d` (or `-MF`) next to a `-c` compile, with `-MT`/`-MQ` naming the target and `-MP` adding an empty rule per header. The prerequisites are the files `cccc` opened[^deps].

```make
main.o: main.c worker.h
worker.h:
```

## Limits

| Limit | Behaviour |
|---|---|
| `-MMD` | Leaves out headers under `/usr/include`, SDK directories and `-isystem` paths |
| Options only `cccc` could act on (`-pedantic`) | Reach the host compiler, not `cccc`'s own diagnostics |
| Several `.c` files on one link line | Built one by one, so whole-program comptime and `static` merging across files do not apply |

## See also

[cli.md](cli.md) · [native.md](native.md) · [warnings.md](warnings.md)

[^deps]: Bundled headers served from memory do not appear; see [native.md](native.md).
