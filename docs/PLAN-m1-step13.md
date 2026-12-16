# m1 step 13: Test mode and build as libraries

**Status: in progress, in six parts (13a–13f).** Part of [PLAN-m1.md](PLAN-m1.md), issue [#34](https://github.com/takeiteasy/cccc/issues/34). Test mode and the build tool stop being compiler modes; `--build` goes.

## Decisions

| Question | Decision |
|---|---|
| Build entry | `@build` factories own `cccc build`: named targets run, with no names the `@build(default)` ones run, and none marked default lists the targets and fails. With no factories, a plain `int main(int argc, char **argv)` is the entry and calls `BuildNew(argc, argv)`. In a mixed file `main` stays the program's |
| Removed | The `[[cccc::build]]` entry attribute, `build_main`, `--build-entry`, then `--build` |
| Attribute names | `[[cccc::build_target]]` becomes `[[cccc::build]]` (`@build`), and `@build("default")` marks the default (`default` is a keyword, so it is a string); `@test` keeps its name |
| Runner | The host C runner (graph, jobs, cache, `RunCustom` shell) stays; its natives register when `<cccc/building.h>` is in use, not by a mode flag |
| Chaining | `cccc test x.c build test -j8`: a subcommand or `[commands]` word starts the next command, `./name` is a file, `build` takes the rest of the line, `run` chains only before `--`; the first non-zero exit stops the chain |
| Test-gated builds | Chaining, plus `TestStep(b, name, glob, flags)` |
| Headers | Still injected by the source scan; explicit includes are [#85](https://github.com/takeiteasy/cccc/issues/85) |

## Parts

| Part | Issue | Scope |
|---|---|---|
| 13a | [#268](https://github.com/takeiteasy/cccc/issues/268) | Command chaining (done) |
| 13b | [#269](https://github.com/takeiteasy/cccc/issues/269) | Build entry, `@build`, `build_mode` out of core (done; the `@build` marker and its records stay in core's preprocessor until the mode plumbing goes) |
| 13c | [#270](https://github.com/takeiteasy/cccc/issues/270) | Build options as script argv, `TestStep` (done; `main.c` keeps the `--build-NAME` spellings as words until 13f) |
| 13d | [#271](https://github.com/takeiteasy/cccc/issues/271) | Test library; the `ret_fields_pending` seam goes |
| 13e | [#272](https://github.com/takeiteasy/cccc/issues/272) | Negative tests through the driver API |
| 13f | [#273](https://github.com/takeiteasy/cccc/issues/273) | Remove `--build`, migrate every caller |

Each part keeps `test` green: the frozen `build.c` runs the suites until 13f replaces its spelling.
