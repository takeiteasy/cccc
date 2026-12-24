# Watch mode (`--watch`)

`--watch` reruns your work when a source file is saved. A program is hot-reloaded
in place and keeps its state; a `cccc build` script is run again.

```sh
cccc run --watch app.c            # edit app.c: changed functions are redefined
cccc build --watch build.c          # rebuild on every save
```

| You run | A save does |
|---|---|
| `cccc run --watch app.c` | Reloads the changed functions into the running program |
| `cccc run --watch --watch-restart app.c` | Restarts the program |
| `cccc build --watch build.c` | Builds again |
| `cccc run --testing --watch app.c` | Runs the tests, then reloads only if they pass ([below](#gating-on-tests)) |
| `cccc --testing --watch suite.c` | Runs the tests again |

## Running a program

The program starts as usual. When a watched file is saved, the VM reloads it at
its next instruction, with the same rules as the debugger's
[`reload`](debugger-edit.md#reloading-a-file): changed functions are redefined,
globals and statics keep their values, and a frame already inside an old body
finishes in it.

```
$ cccc run --watch app.c
count=1
count=2
reloaded app.c: 1 changed, 2 unchanged, 0 new
count=20
```

- **Refused reloads** (a parse error, a changed signature or struct layout, a use
  of a function or global that is never defined) print the error. The old code keeps running and the next save tries again.
- **Headers:** saving a header reloads the files that include it, directly or
  through another header; unchanged functions are skipped, so only the ones the
  edit touches are redefined. A header a reload starts to include is watched
  from then on.
- **Program exit:** the process waits for the next save and then runs the
  program from the start.
- **Compile errors** at startup print the error and wait for the fix.
- **Comptime errors:** a save whose comptime code reports an error prints it;
  the old code keeps running.
- **Blocking calls:** a program inside `read`, `sleep` or another blocking call
  picks up a reload when the call returns.[^gil]
- **Under `cccc debug`:** a save made while the debugger is at its prompt is applied
  when the program resumes.

Use `--watch-restart` when a change is outside what a reload accepts, or when
the program should start fresh each time.

## Gating on tests

`--testing` with `run` or `debug` runs the suite before each reload. The tests run in a separate cccc process on the saved files, so the program keeps running meanwhile.

```
$ cccc run --testing --watch app.c
count=1
not ok 1 - t_count
watch: tests failed; the running code is unchanged
count=1
reloaded app.c: 1 changed, 2 unchanged, 0 new
count=20
```

- **A failing suite** skips the reload and prints the failures. The edit stays pending; the next save runs the suite again and reloads everything saved since.
- **At startup** a failing suite waits for a save, as a compile error does, instead of exiting.
- **With `build`, `--watch-restart` or a program that exits**, the suite runs again before each rebuild or restart.
- **`cccc --testing --watch suite.c`** runs the suite on each save and builds nothing.

The suite sees the same options as the command, minus `--watch` and the program's arguments. At startup a failing suite watches the input files but not their headers.

## In the REPL

`cccc repl --watch` reloads each file `:load` read when it is saved, as
`:reload` would, and when a header it includes is saved. The message appears at
the prompt without pressing Enter, and a half-typed line is redrawn below it.

```
$ cccc repl --watch
cccc> :load f.c
cccc> f()
(int) 41
reloaded f.c: 1 changed, 0 unchanged, 0 new
cccc> f()
(int) 42
```

A file with statements at file scope cannot be reloaded, as with `:reload`.
`--watch-restart` does not apply to the REPL, and `--watch-clear` does nothing.

## Building

With `cccc build`, the build runs again from scratch on every save. Each run is a
new `cccc` process, so edits to the build script itself apply too.

```
$ cccc build --watch build.c
build succeeded (1 target, 0 errors)
watch: 4 files; waiting for changes
```

The watch set is found automatically:

| Watched | From |
|---|---|
| Sources and `AddInput` files | each target |
| Headers | the compiler's dependency files |
| Deferred globs | `AddSourcesGlobDeferred` patterns |
| The script and the files it includes | the script's own sources |

The output directory and every `DeclareOutput` path are never watched, so a
build cannot trigger itself.

### In the script

`Watch`, `WatchGlob` and `IgnoreWatch` add to or trim the set. `BuildWatching`
tells the script whether it runs under `--watch`.

```c
#include <cccc/building.h>
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *app = Executable(ctx, "app");
    AddSource(app, "src/cccc/main.c");

    Watch(ctx, "config.toml");        // a file the build reads in its own way
    WatchGlob(ctx, "assets/*.png");   // also sees files created later
    IgnoreWatch(ctx, "*.swp");

    if (!BuildWatching(ctx))
        InstallArtifact(ctx, app);    // skip the install step while watching
    return BuildDefault(ctx);
}
```

These calls do nothing without `--watch`.

## Options

| Option | Effect |
|---|---|
| `--watch` | Turns watch mode on. Every option below also turns it on. |
| `--watch-path=PATH` | Also watch a file, or a directory and everything under it. Repeatable. |
| `--watch-ignore=GLOB` | Ignore matching paths. The glob is matched against the full path, the path from the working directory and the file name. Repeatable. |
| `--watch-debounce=MS` | Quiet time that ends a burst of saves. Default 100. |
| `--watch-clear` | Clear the terminal before each restart or rebuild. |
| `--watch-restart` | Restart the program on a save instead of reloading it. Run mode only. |

## Limits

`--watch` cannot be combined with `cccc --testing --native`, `-c`, `-d`, `--emit=preprocessed`,
`--emit=expanded`, `--emit=tokens`, `--emit=ast`, `--vm-profile` or `-o`, and cannot read standard input.

A reload follows the rules in [debugger.md](debugger-edit.md#reloading-a-file): no
layout changes. Changed functions get the program's [function passes](macros-passes.md#live-sessions). Edited comptime code is applied, the functions of the file that
call it are expanded again, and its file-scope comptime calls run again.

[^gil]: Only one guest thread runs at a time, and a reload runs between two
    instructions of the thread that holds the interpreter lock. A thread blocked
    in a host call cannot be interrupted, so the reload waits for it.
    macOS watches directories through FSEvents and Linux through inotify. On
    macOS, arming a directory briefly creates and removes a hidden
    `.cccc-watch-probe-N` file in it, to know the watch is live.
