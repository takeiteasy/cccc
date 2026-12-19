# Driver API

Comptime code can compile other C programs and run them: in a VM of their own, in a forked child, or as a native executable. Include `<cccc/driver.h>` through a comptime block, and grant `fs` (to compile) and `process` (to run) with [`--comptime-allow`](comptime-policy.md).

```c
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <cccc/driver.h>

[[cccc::comptime]]
Node *child_status(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c", "int main(void) { return 7; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunVM(p, NULL) : -1;
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

int status = child_status(); // 7
```

```sh
cccc run -I./include --comptime-allow=fs,process prog.c
```

## Units

A `Unit` collects what one compile needs; `UnitCompile` turns it into a `Program`, or returns `NULL` after printing the diagnostics. Each source is its own translation unit, as with several files on the command line.

| Call | Does |
|---|---|
| `UnitNew()` | An empty unit |
| `UnitAddSource(u, path)` | Adds a source file |
| `UnitAddSourceText(u, name, text)` | Adds source held in a string; diagnostics name it `name` |
| `UnitAddPassSource(u, path)` | Adds a file whose comptime code registers [passes](macros.md) on this unit only |
| `UnitInclude(u, dir)` | `-I dir` |
| `UnitDefine(u, name, value)` | `-D name=value`; a `NULL` value defines it as `1` |
| `UnitOption(u, word)` | One command-line word for the unit's VM: `"-2"`, `"--safety=bounds"`, `"-T"`, `"-ftrap-fp-divzero"` ([safety.md](safety.md)). A unit with no option runs with no detectors. An unknown word or a command-line-only option is a compile error |
| `UnitNative(u)` | Compiles for `RunNative` only: the program may use types the VM cannot run (`_Decimal32/64/128`, `_BitInt` wider than 128), and `RunVM` returns `-1` |
| `UnitCompile(u)` | Compiles: a `Program`, or `NULL` |
| `UnitFree(u)` | Frees the unit; its programs stay valid |

A pass file registers like any other ([`RegisterPass`](macros.md)), and its passes see the whole unit:

```c
// answer_pass.c: every main returns 42.
#pragma cccc comptime include <string.h>

[[cccc::comptime]] Node *answer_pass(Obj *fn) {
    return strcmp(ObjName(fn), "main") ? NULL : Quote("{ return 42; }");
}
[[cccc::comptime]] void register_answer(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(answer_pass));
}
register_answer();
```

## Running

| Call | Result |
|---|---|
| `RunVM(p, options)` | Runs `main` once; a second call, or a `UnitNative` program, returns `-1` |
| `RunNative(p, out, options)` | Lowers the compiled program to C and builds an executable at `out` with the host compiler; `0` on success |
| `Spawn(argv, argc, options)` | Runs a host command, `argv[0]` searched in `PATH` |
| `ProgramFree(p)` | Frees the program |

`RunNative` builds the program `UnitCompile` produced, before or after a `RunVM`: comptime code and passes do not run again, and the libraries named by `#pragma cccc link` are linked.

Each returns the status a shell would report: what `main` returns or `exit` is given, `134` for `abort`, `128 + N` when signal `N` ends the program, and `-1` when it cannot run.

`RunOptions` (all optional; pass `NULL` for none):

| Field | Meaning |
|---|---|
| `argc`, `argv` | Arguments after the program name |
| `isolate` | `RunVM` runs the program in a forked child |
| `timeout_ms` | With `isolate`, or for `RunNative` and `Spawn`: kill the child after this long (status `137`) |
| `stdout_path`, `stderr_path` | With `isolate`, or for `RunNative` and `Spawn`: write the output to these files |

`RunNative` with options builds in a forked child, so the lowering diagnostics and the host compiler's output follow `stdout_path` and `stderr_path`:

```c
RunOptions o  = {0};
o.stderr_path = "build-errors.txt";
int rc = RunNative(p, "prog", &o); // non-zero when the build fails
```

### In-process or isolated

By default `RunVM` runs the program in the compiling process. `exit`, `_Exit`, `quick_exit` and `abort` end the program's run, not the compile: `atexit` handlers and destructors run first, and the first of these calls sets the status, as it would end a process.

The program shares the process with the compile, so a crash ends the compile, and memory the program corrupts belongs to the compile too. Threads it leaves running keep running. Set `isolate` for code that may crash, hang or misbehave:

```c
RunOptions o = {0};
o.isolate    = true;
o.timeout_ms = 1000;
int rc = RunVM(p, &o); // 139 for a segfault, 137 on timeout
```
