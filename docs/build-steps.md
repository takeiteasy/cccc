# Custom Build Steps

Run arbitrary commands as nodes in the build graph.

```c
BuildTarget *gen = RunCustom(ctx, "gen-headers", "python3 tools/gen.py > include/gen.h");
AddInput(gen, "tools/gen.py");
DeclareOutput(gen, "include/gen.h");

BuildTarget *core = StaticLib(ctx, "core");
AddSourcesGlob(core, "src/*.c");
DependsOn(core, gen);       // core waits for gen; no -lgen-headers
LinkWith(app, core);        // app gets -lcore
```

| Call | Effect |
|---|---|
| `RunCustom(ctx, name, cmd)` | A command step; a non-zero exit stops the build |
| `DependsOn(t, dep)` | Ordering only: `dep` builds first, no `-l` flag |
| `AddInput(t, path)` | A file the step reads |
| `DeclareOutput(t, path)` | A file it writes |
| `StepTimeout(t, secs)` | Wall-clock limit; 0 (the default) means no limit |

Every step runs in its own process group, so the command and anything it
spawned are handled as one. When a `StepTimeout` limit passes the step and
every process below it is killed, including the steps of a nested `cccc build`
that run in groups of their own, and the step fails. One wedged command cannot
stall the build until the outer timeout — useful for a step that runs a test
binary, where a hang is the failure being looked for.

Interrupting the build (`Ctrl-C`, `SIGTERM`, `SIGHUP`) kills the running step's
group before the driver exits, so no command outlives the build. A job started
with `&` is in that group, so a timeout or an interrupt kills it too. A signal the
build already ignores stays ignored, so `nohup` still works; `Ctrl-Z` suspends
the driver but not a running step. The same signals sent to the driver alone
(`kill -TERM <pid>`) also reach the per-target and compiler children of the build.

```c
BuildTarget *suite = RunCustom(ctx, "run-suite", "./app --selftest");
StepTimeout(suite, 600);
```

With at least one input and one output, the step is skipped (`(up to date)`) when every output is at least as new as every input. It does not depend on `--cache`. With no `AddInput` it runs every build; `DeclareOutput` alone only lets `TargetOutput()` resolve a path ([build-sources.md](build-sources.md)).

## Test steps

`TestStep` runs `cccc --testing` on every file matching a glob, one step each, under an aggregate target other targets can depend on:

```c
BuildTarget *tests = TestStep(ctx, "tests", "tests/test_*.c", "-Iinclude");
DependsOn(release, tests);              // release builds only after the tests pass
```

A file's own leading `// CCCC_FLAGS:` line adds to the flags (`--testing` is implied). `TestStepWith(ctx, tool, name, glob, flags)` runs the `cccc` that the `CcccExecutable` target `tool` builds, instead of the running one.

## The command shell

Commands run through a built-in POSIX-like shell (`src/cccc/build_shell.c`).

| Supported | Notes |
|---|---|
| Pipes `\|` | All stages start together; `producer \| head` stops the producer cleanly |
| Redirects `<`, `>`, `>>` | Any number per command; for two of the same direction the last wins |
| `;`, `&`, `&&`, `\|\|` | Real short-circuiting; a `cmd &` job belongs to the step, which waits for it before finishing (its exit status is ignored) |
| Builtins `cd`, `pwd`, `exit` | Honour redirects and pipes; as a pipeline stage they run in a subshell, so `cd sub \| cmd` does not change the directory |
| Quoting | `'...'` literal; `"..."` allows `\"`, `\\`, `\$`, `\<newline>` and expansion |
| `$VAR`, `${VAR}` | Environment value as a single word: never re-split, never globbed |
| `$(cmd)` | Same rules, nestable, trailing newlines stripped[^lex] |

A malformed command exits non-zero with a diagnostic naming the problem.

| Not supported | Use instead |
|---|---|
| `VAR=value cmd` | `env VAR=value cmd args...` |
| Globbing, `~`, backticks, `$1`/`$@`/`$?`, `for`/`if`/`while` | `RunCustom(ctx, "regen", "sh tools/script.sh arg")` |
| Word splitting of `$CFLAGS` | `AddCFlag` per flag |

`SetToolchain(t, cc)` takes one executable path, not a command line: `"clang -arch x86_64"` fails at exec. Use `AddCFlag` or `SetTargetTriple` for extra arguments.

[^lex]: Substitution runs at lex time, before `&&`/`||`/`;` are parsed, so `false && $(cmd)` still runs `cmd`.
