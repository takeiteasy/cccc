# Native Compilation

A bare `cccc file.c` serializes the resolved program back to portable C and builds it with a real host compiler: full toolchain speed, real system libraries, no VM.

The front end (preprocessor, parser, comptime) is the same as a VM build; only what happens after the AST is resolved changes. Hosts: macOS (aarch64), Linux (aarch64, x86_64).

## Output modes

| Flag | Does | Use |
|---|---|---|
| `cccc run` | Compile to bytecode, run in the VM | Debugger, safety checks, no system compiler needed |
| `--emit=expanded` | Print the whole program as C to stdout | See what the host compiler would get, or run your own `cc` |
| `--emit=cbmc` | The same, for the CBMC model checker | [Checking a program](cbmc.md) |
| `--emit=lowered` | Write only what comptime code generated to `-o` (default `./a.gen.c`) | [Generated sources](macros-emit.md) |
| *(none)* | Compile and link (`-o`, default `./a.out`) | The production path |
| `-c` | Compile to an object (`-o`, default `<input>.o`) | Libraries, custom linking |

The serializing modes all follow the rules on this page and in [native-differences.md](native-differences.md).

## Invoking

```sh
cccc -o program program.c
CCCC_NATIVE_CC=clang cccc -o program program.c
cccc -o program a.c b.c c.c      # several inputs, one program
```

The program is whole: all inputs are linked into one AST, serialized to one temporary `.c`, and the host compiler runs once. The host is `CCCC_NATIVE_CC`, else the first of `cc`, `clang`, `gcc` on `PATH`.

## Flags

| Flag | Effect |
|---|---|
| `-I`, `-D`, `-U`, `-L`, `-l` | Forwarded to the host compiler |
| `--std=` | Only picks the `-std=` spelling forwarded ([native-std.md](native-std.md)); the output is always GNU C11 |
| `-- WORDS` | Appended last to the host compiler line (`-O2`, `-g`, `-s`, `-framework X`, an object); see [cli.md](cli.md#forwarding-to-the-host-compiler) |
| `--deps-file=PATH` | Writes a make-style dependency rule for every file the front end opened[^deps] |
| `-S` | Write assembly (`-o`, default `<input>.s`) |
| `-w` | Silence cccc's warnings |

Always added: `-lm`, `-pthread`, `-fsigned-char` (CCCC's `char` is signed everywhere), `-ffp-contract=off` (the VM never fuses `a*b+c`), `-fwrapv` and `-fno-strict-aliasing` (the VM wraps signed overflow and has no aliasing rules) and `-w`. `-fms-extensions` is forwarded when given. Pass `-fsigned-char -ffp-contract=off -fwrapv -fno-strict-aliasing` when compiling `--emit=expanded` or `--emit=lowered` output by hand, plus `-fms-extensions` if the program needs it. Warnings come from CCCC's `-W` options, not the host. A program defining its own library-named function (`double fabs(double)`) also gets `-fno-builtin-fabs`, and one defining `alloca` gets `-fno-builtin-alloca`; pass the same flags when compiling `--emit=expanded` output by hand.

```sh
cccc main.c -o app -- helper.o
cccc main.c -o app -- -framework CoreServices
```

### Object files

```sh
cccc -c lib.c                 # ./lib.o
cccc -c a.c b.c -o ab.o       # several inputs need -o
cc main.c lib.o -o app -lm -pthread
```

Objects from separate `cccc -c` runs link together. `-l` and `-L` are errors with `-c`, `#pragma cccc link` libraries are dropped, and `cccc --testing --native` cannot be combined with it. A `cccc build` script gets objects from a [`CcccObject` target](build-targets.md#target-kinds).

## Tests and build recipes in the same file

| In a bare build | Behaviour |
|---|---|
| `[[cccc::test]]` bodies | Dropped, except under `--testing --native`, whose harness runs them |
| `@build` | Always dropped |

See [build-recipes.md](build-recipes.md#build-recipes-in-a-program-file) and [testing.md](testing.md).

## Options that do not apply

| Option | In native modes |
|---|---|
| `-0`..`-3`, `--safety=`, `-fno-vm-heap`, `-fthread-safety`, `-ftrap-fp-divzero`, `--vm-profile`, `-d`, `--watch` | Errors on the command line, naming `cccc run`; skipped when they come from `.cccc.toml`[^vmopts] |

System headers and URL includes work as described in [headers.md](headers.md) and [headers-native.md](headers-native.md).

## See also

[cc-driver.md](cc-driver.md) · [native-differences.md](native-differences.md) · [native-std.md](native-std.md) · [headers.md](headers.md) · [coverage.md](coverage.md) · [build.md](build.md)

[^vmopts]: One `.cccc.toml` serves both `cccc run` and a bare build; the file's VM-only options apply to `run`, `debug` and `--testing` and are skipped by a compile.
[^deps]: Lists command-line sources, `-include` files and every `#include` resolved from disk; bundled headers served from memory do not appear. It never runs the program, and `cccc build` uses it for `CcccExecutable` header tracking ([build-incremental.md](build-incremental.md#ccccexecutable-and-ccccobject)).
