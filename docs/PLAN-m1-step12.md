# m1 step 12: CLI for libraries

**Status: done, in two parts (12a and 12b).** Part of [PLAN-m1.md](PLAN-m1.md), issue [#33](https://github.com/takeiteasy/cccc/issues/33). Subcommands own their argv, a bare `cccc file.c` is a cc drop-in, and comptime add-ons load from the command line.

## Done when

**12a: subcommands and the drop-in**

- `cccc run`, `test`, `debug`, `build` and `repl` work; each owns its options.
- A bare `cccc file.c` builds a native executable, `cccc -c file.c` writes an object, `--lowered` writes lowered C, and `-c=<format>` is an error.
- VM-only options on a bare compile are errors that name `cccc run`.
- `-g`, `-S`, `-w`, `-C` and `-s` carry their cc meanings.
- Docs, examples, smoke scripts, test runners and `build.c` use the new spellings.

**12b: add-ons and project commands**

- `--plugin=NAME` and `--plugin-opt=key=value` load and configure a comptime add-on; `PluginOption(key)` reads the value.
- `UnitOption` sets a driver `Unit`'s options, safety names included.
- A `[commands]` table in `.cccc.toml` defines project commands (trust class).

Both parts: `test` and the touched loose area targets pass, and `CHANGELOG.md` has the entry. The seam inventory has no step-12 rows.

## Decisions

| Question | Decision |
|---|---|
| `cccc build` | Sets `cccc build` mode; `cccc build` stays as a synonym until step 13 |
| `cccc test` | Subcommand; `-t/--testing` goes. `--test=`, `--test-suite=`, `--list-tests`, `--fail-fast`, `--test-timeout=`, `--test-format=` and `--native` belong to it |
| `--run` | Removed; so are the test-gated builds (`--testing` combined with `-c`/`cccc build`) |
| Program arguments | Sources run up to `--`; the program gets `argv[0]` plus what follows |
| `cccc debug` | `cccc debug [opts] files [-- args]`; debug-on-crash stays automatic under `run` on a terminal |
| `cccc repl` | Subcommand; `-r/--repl` goes |
| Bare `cccc files` | Native executable: `./a.out` or `-o`; `cccc -` compiles stdin, `cccc run -` runs it |
| `-c` | Object file, no argument; `-c=native` goes |
| Lowered C | `-m` unchanged; `-c=generated` becomes `--lowered` (`-o`, default `./a.gen.c`). A single `--emit` flag for the dump modes is a later cleanup |
| VM-only options on a compile | Errors naming `cccc run`: `-0`..`-3`, `--safety=`, `-V`, `-T`, `--trap-fp-divzero`, `--vm-profile`, `-d`, watch options. `--test-run` stays a compile option |
| VM-only options from a config file | Only the command line errors on a bare compile; a config file's copy is skipped for a compile and applies under `run`, `debug` and `test` |
| Dump modes | `-E`, `-m`, `-a`, `-p`, `-J` and `--lowered` are bare-compile modes and error under a subcommand; `-d` belongs to `run` and `debug`; `-j` stays general |
| cc letters | `-g` debug info, `-S` assembly, `-w` silence warnings, `-C` keep comments (with `-E`), `-s` strip; the old meanings are long-only (`--debug`, `--no-stdlib`, `--Werror`, `--no-comptime`, `--std=`) |
| `-X` | Stays `--no-preprocess` |
| Add-on library | `--plugin=NAME`: a path as given, else `<NAME>.c` in the `-I` directories, then the bundled plugin directory; loaded as a comptime-only pass source |
| Add-on options | `--plugin-opt=key=value` (repeatable); `PluginOption(key)` returns the value or `NULL` |
| Config classes | `plugin` trust, `plugin-opt` free; the subcommands are command line only |
| `UnitOption` | `void UnitOption(Unit *u, const char *opt)`, one argv word; free options always, trust options when the comptime policy grants `process`, anything else an error naming its class |
| Project commands | `[commands]` table, `bench = "run -2 bench.c -- 100"` makes `cccc bench`; split like a shell word list, no shell; may not shadow a subcommand; each entry is a trust grant |

## Order (12a)

| # | Change | Keeps `test` green because |
|---|---|---|
| 1 | Subcommand dispatch, additive (done) | a bare invocation still runs |
| 2 | Runners, scripts and smoke tests move to `run`/`test`/`debug`/`repl` (done) | both spellings work |
| 3 | A bare invocation builds; `-c` is an object; `--lowered` (done) | every caller already says `run` |
| 4 | VM-only options error on a compile (done) | callers use `run` |
| 5 | cc letters (done; `-C` waits on #266) | old letters were migrated in 2 and 3 |
| 6 | Config classes and `-h` text (done) | |
| 7 | Docs, README, `docs/cli.md`, `CHANGELOG.md` (done) | |

## Order (12b)

| # | Change |
|---|---|
| 1 | `--plugin`, `--plugin-opt` and `PluginOption` (done) |
| 2 | `UnitOption` (done): the VM flag options (`-0`..`-3`, `--safety=`, `-T`, `--trap-fp-divzero`) are shared with the command line; `-V` and `--std=` are not covered |
| 3 | `[commands]` (done) |
| 4 | Docs, `CHANGELOG.md` (done) |
