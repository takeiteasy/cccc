# Command line

`cccc` is a `cc` drop-in: a bare `cccc file.c` builds a native executable. Subcommands compile, run, debug, build and repl; `--testing` runs the tests.

## Subcommands

The first word may name one. It owns the rest of the command line.

| Command | Does |
|---|---|
| `cccc file.c...` | Build a native executable: `./a.out`, or `-o` ([native.md](native.md)) |
| `cccc compile file.c...` | The same as a bare `cccc`, named; a [config](config.md#default-command) can change what the bare form means |
| `cccc run file.c... [-- args]` | Run `main()` on the VM; the words after `--` are the program's arguments |
| `cccc debug file.c... [-- args]` | Run under the interactive debugger ([debugger.md](debugger.md)) |
| `cccc build file.c` | Run a build script ([build.md](build.md)) |
| `cccc repl` | Interactive prompt, no input file ([repl.md](repl.md)) |

`cccc -` compiles standard input; `cccc run -` runs it. `cccc --testing file.c...` runs the `[[cccc::test]]` functions ([testing.md](testing.md)); next to a subcommand it gates that command.

```sh
cccc hello.c && ./a.out
cccc run a.c b.c -- x y        # sources up to --, program arguments after
cccc --testing suite.c --fail-fast
```

## Gating a mode on tests

A bare `cccc --testing` runs the suite and builds nothing. With `compile`, `run`, `debug` or `build` it runs the suite first and stops if a test fails:

```sh
cccc --testing app.c              # run the tests only
cccc compile --testing app.c      # build ./a.out only if the tests pass
cccc run --testing app.c          # run main() only if they pass
cccc build --testing build.c -j8  # run the script's tests, then the build
```

A bare `cccc --testing` with `-o`, `-c`, `-S` or `--emit` gates that output too (`cccc --testing app.c -o app`); `compile --testing` is the plain spelling.

The tests are the ones in the command's own inputs; the exit status of a failed gate is the suite's. A file with no tests is an error. The input is compiled once for the suite and once for the command; a warning both give is shown once. `--native` runs the native harness (`cccc --testing --native suite.c`); with `-o` and no `-c`/`-S`/`--emit` the `-o` names that harness. Inside a build script, `TestStep` makes a target depend on tests ([build-steps.md](build-steps.md#test-steps)).

## Output of a bare compile

| Flag | Writes |
|---|---|
| *(none)* | An executable (`-o`, default `./a.out`) |
| `-c` | An object file (`-o`, default `<input>.o`); several inputs need `-o` |
| `-S` | Assembly (`-o`, default `<input>.s`) |
| `--emit=lowered` | What comptime code generated, as C (`-o`, default `./a.gen.c`); see [macros-emit.md](macros-emit.md) |
| `--emit=KIND` | Text to standard output; `KIND` is `preprocessed`, `expanded` (the whole program as lowered C), `cbmc` (the same for the [CBMC](cbmc.md) model checker), `tokens`, `ast` or `decls` (declarations as JSON) |

`--emit` belongs to a bare `cccc` or `cccc compile`; under a subcommand it is an error naming the bare form, and it cannot be combined with `-c` or `-S`. `-d` (disassemble) belongs to `run` and `debug`.

## Forwarding to the host compiler

Words after `--` go last on the host compiler's command line, so they can override the flags `cccc` adds:

```sh
cccc app.c -o app -- -O2 -g -framework Cocoa
cccc -c lib.c -- -O2
cccc --testing --native suite.c -- -fsanitize=address
```

| Command | Words after `--` |
|---|---|
| `cccc file.c`, `-c`, `-S`, `--test-run` | The host compiler |
| `cccc --testing --native` | The host compiler |
| `cccc run`, `cccc debug` | The program's arguments |
| `cccc build` | The build script's `BuildArgv` |

A bare compile that builds nothing (`--emit=ast`) and `--testing` without `--native` reject words after `--`. They have no config key.

## cc letters

`-c`, `-S`, `-o`, `-I`, `-D`, `-U`, `-L`, `-l` and `-w` mean what they do in `cc`, `-std=X` is `--std=X` and `-include` is `--prelude`. `-O`, `-g`, `-s` and `-x` are not options; pass them after `--`. For a full gcc command line (a Makefile's `CC`), use [`tools/cccc-cc`](cc-driver.md).

## -f flags

Boolean switches are `-fNAME`, as in `cc`:

| Flag | Does |
|---|---|
| `-fms-extensions` | A tagged struct with no member name is a member |
| `-fno-comptime`, `-fno-preprocess` | Skip the comptime phase, the preprocessor |
| `-ffreestanding` | The program gets no library functions[^freestanding] |
| `-fasm-passthru` | Compile `asm` statements with the host compiler |
| `-fno-vm-heap`, `-fthread-safety`, `-ftrap-fp-divzero`, `-fno-ffi` | [VM-only](#vm-only-options) switches |

In `.cccc.toml` a flag is a key named without the `-f`: `thread-safety = true`.

[^freestanding]: Headers still parse, but a call to a library function the program does not define is `undefined function`. `-lc` gives the library back. Another `-l` library gives back the functions the program declares `extern` and that library defines; a library's own dependencies count, so `-lm` can also provide `printf` where libm links libc. Comptime code keeps the library, `__STDC_HOSTED__` is `0`, and `--testing` cannot be combined with it. A native build passes the flag to the host compiler, which still links library calls the program leaves undefined.

## Help

`cccc -h` lists the commands and the options of a bare compile. `cccc run -h`, `cccc debug -h`, `cccc build -h` and `cccc repl -h` list the options that command takes.

## VM-only options

The VM runs only under `run`, `debug` and `--testing`. A bare compile rejects the options that configure it and names the fix:

```
$ cccc -2 prog.c
error: -0..-3 is a VM option; use cccc run
```

| Option | Does |
|---|---|
| `-0`..`-3`, `--safety=` | [Safety](safety.md) detectors |
| `-fno-vm-heap`, `-fthread-safety`, `-ftrap-fp-divzero` | Host allocator, thread-safety diagnostics, FP divide trap |
| `--vm-profile`, `-d` | Opcode profile, disassembly |
| `--watch` and its options | [Hot reload](watch.md) |

The same option read from `.cccc.toml` is skipped by a bare compile and applied by `run`, `debug` and `--testing`, so one config file serves both ([config.md](config.md)). `--test-run` stays a compile option: it runs the program on the VM first, then builds ([safety.md](safety.md)).

`cccc NAME` also runs a project command from the `[commands]` table in `.cccc.toml` ([config.md](config.md#project-commands)).

## Plugins

`--plugin=NAME` loads a comptime add-on into any compile or run, and `--plugin-opt=key=value` configures it ([macros-passes.md](macros-passes.md#plugins)).

## Test options

`--test=`, `--test-suite=`, `--list-tests`, `--fail-fast`, `--test-timeout=`, `--test-format=` and `--native` need `--testing`; without it they are errors.

## See also

[getting-started.md](getting-started.md) · [cc-driver.md](cc-driver.md) · [config.md](config.md) · [native.md](native.md) · [testing-running.md](testing-running.md)
