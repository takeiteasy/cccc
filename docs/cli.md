# Command line

`cccc` is a `cc` drop-in: a bare `cccc file.c` builds a native executable. Subcommands run, test, debug and build.

## Subcommands

The first word may name one. It owns the rest of the command line.

| Command | Does |
|---|---|
| `cccc file.c...` | Build a native executable: `./a.out`, or `-o` ([native.md](native.md)) |
| `cccc run file.c... [-- args]` | Run `main()` on the VM; the words after `--` are the program's arguments |
| `cccc test file.c...` | Run the `[[cccc::test]]` functions ([testing.md](testing.md)) |
| `cccc debug file.c... [-- args]` | Run under the interactive debugger ([debugger.md](debugger.md)) |
| `cccc build file.c` | Run a build script ([build.md](build.md)); `--build` is a synonym |
| `cccc repl` | Interactive prompt, no input file ([repl.md](repl.md)) |

`cccc -` compiles standard input; `cccc run -` runs it.

```sh
cccc hello.c && ./a.out
cccc run a.c b.c -- x y        # sources up to --, program arguments after
cccc test suite.c --fail-fast
```

## Chaining commands

A subcommand word, or a [project command](config.md), after a command's own words starts the next command. The commands run in order and the chain stops at the first non-zero status, which becomes `cccc`'s.

```sh
cccc test suite.c build build.c -j8   # build only if the tests pass
cccc test a.c run b.c -- arg         # arguments after -- belong to the program
```

| Rule | Example |
|---|---|
| `build` takes the rest of the line, so it is always last | `cccc test a.c build build.c test` builds the target `test` |
| Words after `--` are program arguments, never commands | `cccc run a.c -- test` |
| The value of an option is not a command | `cccc run -I test a.c` |
| A file named like a command is written `./name` | `cccc run ./run` |

## Output of a bare compile

| Flag | Writes |
|---|---|
| *(none)* | An executable (`-o`, default `./a.out`) |
| `-c` | An object file (`-o`, default `<input>.o`); several inputs need `-o` |
| `-S` | Assembly (`-o`, default `<input>.s`) |
| `--lowered` | The program as lowered C (`-o`, default `./a.gen.c`) |
| `-E`, `-m`, `-p`, `-a`, `-J` | Text to standard output: preprocessed source, macro-expanded C, tokens, AST, declarations as JSON |

The dump modes and `--lowered` belong to a bare `cccc`; under a subcommand they are errors naming the bare form. `-d` (disassemble) belongs to `run` and `debug`.

## cc letters

| Flag | Meaning |
|---|---|
| `-c`, `-S`, `-o`, `-I`, `-D`, `-U`, `-L`, `-l`, `-O<n>` | As in `cc` |
| `-g` | Debug info, forwarded to the host compiler |
| `-s` | Strip the binary |
| `-w` | Silence every warning |
| `-std=X` | Same as `--std=X` |
| `-x c` | Accepted; every input is C |

`-C` (keep comments with `-E`) is not supported yet.

Options with no cc meaning are long-only: `--debug`, `--no-stdlib`, `--Werror`, `--no-comptime`, `--std=`.

## VM-only options

The VM runs only under `run`, `debug` and `test`. A bare compile rejects the options that configure it and names the fix:

```
$ cccc -2 prog.c
error: -0..-3 is a VM option; use cccc run
```

| Option | Does |
|---|---|
| `-0`..`-3`, `--safety=` | [Safety](safety.md) detectors |
| `-V`, `-T`, `--trap-fp-divzero` | Host allocator, thread-safety diagnostics, FP divide trap |
| `--vm-profile`, `-d` | Opcode profile, disassembly |
| `--watch` and its options | [Hot reload](watch.md) |

The same option read from `.cccc.toml` is skipped by a bare compile and applied by `run`, `debug` and `test`, so one config file serves both ([config.md](config.md)). `--test-run` stays a compile option: it runs the program on the VM first, then builds ([safety.md](safety.md)).

`cccc NAME` also runs a project command from the `[commands]` table in `.cccc.toml` ([config.md](config.md#project-commands)).

## Plugins

`--plugin=NAME` loads a comptime add-on into any compile or run, and `--plugin-opt=key=value` configures it ([macros-passes.md](macros-passes.md#plugins)).

## Test options

`--test=`, `--test-suite=`, `--list-tests`, `--fail-fast`, `--test-timeout=`, `--test-format=` and `--native` belong to `cccc test`; `cccc run` rejects them.

## See also

[getting-started.md](getting-started.md) · [config.md](config.md) · [native.md](native.md) · [testing-running.md](testing-running.md)
