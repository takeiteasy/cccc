# Native Compilation

A bare `cccc file.c` serializes the resolved program back to portable C and builds it with a real host compiler: full toolchain speed, real system libraries, no VM.

The front end (preprocessor, parser, comptime) is the same as a VM build; only what happens after the AST is resolved changes. Hosts: macOS (aarch64), Linux (aarch64, x86_64).

## Output modes

| Flag | Does | Use |
|---|---|---|
| `cccc run` | Compile to bytecode, run in the VM | Debugger, safety checks, no system compiler needed |
| `-m` / `--dump-expanded` | Print the serialized C to stdout | See what the host compiler would get |
| `--lowered` | Write C to `-o` (default `./a.gen.c`) | Build systems that run their own `cc` |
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
| `-I`, `-D`, `-U`, `-L`, `-l`, `-O<n>` | Forwarded to the host compiler |
| `--std=` | Only picks the `-std=` spelling forwarded ([native-std.md](native-std.md)); the output is always GNU C11 |
| `--link-arg=ARG` | Appended verbatim to the link line (repeatable; not with `-c`) |
| `--deps-file=PATH` | Writes a make-style dependency rule for every file the front end opened[^deps] |
| `-g` | Debug info, forwarded to the host compiler |
| `-s` | Strip the binary (link only) |
| `-S` | Write assembly (`-o`, default `<input>.s`) |
| `-w` | Silence cccc's warnings |
| `--no-emit-tests` | Drops `[[cccc::test]]` bodies from the output |

Always added: `-lm`, `-pthread`, `-fsigned-char` (CCCC's `char` is signed everywhere), `-ffp-contract=off` (the VM never fuses `a*b+c`), `-fwrapv` and `-fno-strict-aliasing` (the VM wraps signed overflow and has no aliasing rules) and `-w`. `-fms-extensions` is forwarded when given. Pass `-fsigned-char -ffp-contract=off -fwrapv -fno-strict-aliasing` when compiling `-m` or `--lowered` output by hand, plus `-fms-extensions` if the program needs it. Warnings come from CCCC's `-W` options, not the host. A program defining its own library-named function (`double fabs(double)`) also gets `-fno-builtin-fabs`, and one defining `alloca` gets `-fno-builtin-alloca`; pass the same flags when compiling `-m` output by hand.

```sh
cccc main.c --link-arg=helper.o -o app
cccc main.c --link-arg=-framework --link-arg=CoreServices -o app
```

### Object files

```sh
cccc -c lib.c                 # ./lib.o
cccc -c a.c b.c -o ab.o       # several inputs need -o
cc main.c lib.o -o app
```

`-l`, `-L` and `--link-arg` are errors with `-c`, `#pragma cccc link` libraries are dropped, and `cccc test --native` cannot be combined with it. A `--build` script gets objects from a [`CcccObject` target](build-targets.md#target-kinds).

## Tests and build recipes in the same file

| In a bare build | Behaviour |
|---|---|
| `[[cccc::test]]` bodies | Emitted, but each `Assert*` prints "called outside a test run" and returns |
| `[[cccc::build]]` / `[[cccc::build_target]]` | Always dropped |

See [build-recipes.md](build-recipes.md#build-recipes-in-a-program-file) and [testing.md](testing.md).

## Options that do not apply

| Option | In native modes |
|---|---|
| `-0`..`-3`, `--safety=`, `-V`, `-T`, `--trap-fp-divzero`, `--vm-profile`, `-d`, `--watch` | Errors on the command line, naming `cccc run`; skipped when they come from `.cccc.toml`[^vmopts] |

System headers and URL includes work as described in [headers.md](headers.md) and [headers-native.md](headers-native.md).

## See also

[native-differences.md](native-differences.md) · [native-std.md](native-std.md) · [headers.md](headers.md) · [coverage.md](coverage.md) · [build.md](build.md)

[^vmopts]: One `.cccc.toml` serves both `cccc run` and a bare build; the file's VM-only options apply to `run`, `debug` and `test` and are skipped by a compile.
[^deps]: Lists command-line sources, `-include` files and every `#include` resolved from disk; bundled headers served from memory do not appear. It never runs the program, and `--build` uses it for `CcccExecutable` header tracking ([build-incremental.md](build-incremental.md#ccccexecutable-and-ccccobject)).
