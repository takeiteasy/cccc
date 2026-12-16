# m1 step 13: Build as a library

**Status: in progress, in parts 13b–13f.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#34](https://github.com/takeiteasy/cccc/issues/34). The build tool stops being a compiler mode; `--build` goes. Test mode stays in core (see below).

## Decisions

| Question | Decision |
|---|---|
| Build entry | `@build` factories own `cccc build`: named targets run, with no names the `@build(default)` ones run, and none marked default lists the targets and fails. With no factories, a plain `int main(int argc, char **argv)` is the entry and calls `BuildNew(argc, argv)`. In a mixed file `main` stays the program's |
| Removed | The `[[cccc::build]]` entry attribute, `build_main`, `--build-entry`, then `--build` |
| Attribute names | `[[cccc::build_target]]` becomes `[[cccc::build]]` (`@build`), and `@build("default")` marks the default (`default` is a keyword, so it is a string); `@test` keeps its name |
| Runner | The host C runner (graph, jobs, cache, `RunCustom` shell) stays; its natives register when `<cccc/building.h>` is in use, not by a mode flag |
| Test-gated builds | `cccc test x.c && cccc build build.c`, or `TestStep(b, name, glob, flags)` inside the build graph |
| Test mode | Stays in core: negative tests need their record before the function body is parsed, `#pragma cccc suite` state is gone once preprocessing ends, and the native harness is part of the serializer. A library would need early handlers, keyed arguments and marker declarations, which is more core than it removes. A guest-C test runner is a possibility for m2+ |
| Headers | Still injected by the source scan; explicit includes are [#85](https://github.com/takeiteasy/cccc/issues/85) |

## Parts

| Part | Issue | Scope |
|---|---|---|
| 13b | [#269](https://github.com/takeiteasy/cccc/issues/269) | Build entry, `@build`, `build_mode` out of core (done; the `@build` marker and its records stay in core's preprocessor until the mode plumbing goes) |
| 13c | [#270](https://github.com/takeiteasy/cccc/issues/270) | Build options as script argv, `TestStep` (done; `main.c` keeps the `--build-NAME` spellings as words until 13f) |
| 13d | [#271](https://github.com/takeiteasy/cccc/issues/271) | Chaining reverted; `ret_fields_pending` moves into core and its seam row goes (done) |
| 13f | [#273](https://github.com/takeiteasy/cccc/issues/273) | Remove `--build`, migrate every caller |

Each part keeps `test` green: the frozen `build.c` runs the suites until 13f replaces its spelling.
