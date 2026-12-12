# m1 step 10: driver API and debugger split

**Status: done** (`7312fcd2` hooks, `7442108c` include resolver, `af775620` pipeline, then the driver API; user guide [driver.md](driver.md)). Part of [PLAN-m1.md](PLAN-m1.md), issue [#32](https://github.com/takeiteasy/cccc/issues/32). Step 10 takes the core's last calls into tooling and turns them into hooks, and gives comptime libraries a way to compile and run other programs. [Step 11](PLAN-m1-step11.md) (VM safety) builds on the fault slot added here.

## Done when

- `src/core/` and `src/stdlib/` call nothing in `debugger.c`, `reload.c` or `url_fetch.c`: the first three [seam inventory](PLAN-m1.md#seam-inventory) rows are gone, and a smoke check keeps them gone.
- The debugger engine lives in core; `src/cccc/debugger.c` holds only the REPL UI, conditions and `fix`.
- `include/cccc/driver.h` gives comptime code `Unit`, `Program`, `RunVM`, `RunNative` and `Spawn`, with docs, tests and policy rows.
- `main.c` compiles through the same pipeline the driver API uses.
- `test`, `test_smoke`, `test_native_loose` and `tools/doclinks.c` pass; `CHANGELOG.md` has the entry.
- `bench_compare` shows no benchmark more than about 3% slower than the baseline taken before the step.

## Decisions

| Question | Decision |
|---|---|
| Debugger split | Engine in core behind `VmDebugHooks`; REPL UI in cccc, run as `cccc debug` from step 12 |
| `RunVM` model | A nested VM in the same process; `RunOptions.isolate` forks a child for code that may crash or corrupt memory |
| API shape | Handles plus options: `Unit` builds up a compile, `Program` is its result |
| Passes on a `Unit` | From source: a pass file compiles into the nested unit's comptime and registers with `RegisterPass` there; no function pointers cross VMs |
| URL includes | An include-resolver hook in core; `url_fetch.c` registers one |
| Header | `include/cccc/driver.h`, included explicitly (in line with [#85](https://github.com/takeiteasy/cccc/issues/85)) |

## Debugger hooks

The VM reaches tooling through one struct, set like `ComptimeVmHooks` (`src/cccc.h`): a pointer on the VM, a default installed by a constructor in cccc, NULL in a core-only build.

```c
typedef enum {
    DBG_STOP_ENTRY,      // debugger_run, before main
    DBG_STOP_BREAKPOINT,
    DBG_STOP_STEP,       // single step, step over, step out
    DBG_STOP_WATCH,
    DBG_STOP_TRAP,       // BTRAP, raise(SIGTRAP)
    DBG_STOP_FAULT,      // VM-detected error; safety reports here (step 11)
    DBG_STOP_HOST_SIGNAL,
} DbgStopReason;

typedef struct DbgStop {
    DbgStopReason reason;
    int           index;      // breakpoint or watchpoint
    int           access;     // WATCH_READ or WATCH_WRITE
    int           signal;     // DBG_STOP_HOST_SIGNAL, SIGTRAP
    void         *addr;       // fault or watch address
    const char   *what;       // fault kind, NULL otherwise
} DbgStop;

typedef struct VmDebugHooks {
    void (*stop)(VirtualMachine *vm, const DbgStop *why);
    bool (*condition)(VirtualMachine *vm, Breakpoint *bp);
    void (*drop_condition)(VirtualMachine *vm, Obj *cond_fn);
    void (*safe_point)(VirtualMachine *vm); // --watch reload
} VmDebugHooks;
```

- `stop` is today's `cc_debug_repl`. It may schedule a frame operation (`vm->dbg.pending_op`), which the dispatch loop applies as it does now.
- `condition` evaluates a conditional breakpoint. Conditions compile through the comptime session, so they stay in cccc; a breakpoint with a condition and no hook never fires.
- `safe_point` replaces the direct `cc_watch_apply` call. `_cccc_watch_pending` becomes the core's `cc_safe_point_pending`, set through `cc_request_safe_point()`; it stays process-wide because the watcher thread that sets it has no VM.

### Call sites

| Today | After |
|---|---|
| `VM_TRAP_OR_RETURN` → `cc_debug_repl` (`vm.c:581`) | `stop(DBG_STOP_FAULT)`, `what` from `cccc_vm_note_fault` |
| breakpoint, step, step-over and step-out checks (`vm.c:707-735`) | core engine, then `stop(...)` |
| `cc_watch_apply` (`vm.c:637`) | `safe_point` |
| `debugger_init` (`vm.c:1226`) | `cc_debug_init` |
| `debugger_run` (`vm.c:2777`) | core: set PC to `main`, `stop(DBG_STOP_ENTRY)`, `vm_eval` |
| `op_BTRAP_fn`, SIGTRAP in `raise` (`ops.c`) | `stop(DBG_STOP_TRAP)` |
| `cc_debug_repl_host_fault` (`host_signal.c:352`) | `stop(DBG_STOP_HOST_SIGNAL)` |
| `WATCHPOINT_CHECK` → `debugger_check_watchpoint` (`internal.h`) | core engine, then `stop(DBG_STOP_WATCH)` |
| `cc_is_valid_vm_address` (`dump.c`) | defined in core |

### What moves

A new `src/core/debug.c` takes the engine from `src/cccc/debugger.c`. The banners and `printf` messages in these functions move to the UI, so the engine reports through return values and `DbgStop` instead.

| To core | Stays in cccc |
|---|---|
| `cc_is_valid_vm_address`, `cc_pc_to_name` | `debug_repl` and its commands, help, printing |
| `debugger_init`, breakpoint and watchpoint tables (`cc_add_breakpoint`, `cc_remove_breakpoint`, `cc_add_watchpoint`, the checks) | condition compile and evaluation (`debugger_compile_condition_once`, `debugger_eval_condition`) |
| source map lookups (`cc_get_source_location`, `cc_find_pc_for_source`, `cc_find_function_entry`, `cc_lookup_symbol`) | `fix`, `fix-edit`, `return <expr>` (compile through the session) |
| frame walk and selection (`debugger_collect_frames`, `cc_debug_frame_count`, `cc_debug_select_frame`) | the runtime symbolizer (`cc_load_symbolize_runtime`) |
| `restart` and owed cleanups (`cc_debug_restart`, `debugger_run_owed`) | |

## Include resolver

```c
typedef struct IncludeResolver {
    bool  (*claims)(const char *name);          // is_url
    char *(*resolve)(VirtualMachine *vm, const char *name); // local path or NULL
} IncludeResolver;
```

`preprocess.c` asks the resolver before its own search, at the five `is_url` sites, including `__has_include`. `serialize_program.c` uses `claims` to keep a URL `#include` line out of lowered C. `url_fetch.c` registers the resolver; without curl, `resolve` reports the error it reports today. `--watch` and the build cache keep tracking the cached file, because they see the path `resolve` returns.

## Driver API

### Pipeline

`main.c` holds the compile pipeline (preprocess, parse, comptime expansion, passes, link, codegen) inline, with the CLI options. It moves into `src/cccc/driver.c` as `cc_unit_compile`, driven by a `Unit` that holds what the options set today. `main.c` fills a `Unit` from argv and calls it, so the CLI and comptime libraries share one path, and step 12's subcommands are thin.

### Comptime API

```c
#include <cccc/driver.h>

Unit    *UnitNew(void);
void     UnitAddSource(Unit *u, const char *path);
void     UnitAddSourceText(Unit *u, const char *name, const char *text);
void     UnitInclude(Unit *u, const char *dir);
void     UnitDefine(Unit *u, const char *name, const char *value);
void     UnitAddPassSource(Unit *u, const char *path);
Program *UnitCompile(Unit *u);             // NULL after diagnostics
void     UnitFree(Unit *u);

typedef struct RunOptions {
    int          argc;
    char       **argv;
    bool         isolate;    // fork a child for this run
    int          timeout_ms; // isolate only; 0 is none
    const char  *stdout_path, *stderr_path; // capture, or NULL
} RunOptions;

int  RunVM(Program *p, const RunOptions *o);   // exit status
int  RunNative(Program *p, const char *out);   // 0 after writing an executable
int  Spawn(const char **argv, int argc, const RunOptions *o); // a counted array, which the builtin checks
void ProgramFree(Program *p);
```

- A general `UnitOption` (command-line option names checked against `config.c`) is left for step 12, where the CLI shares the option table; step 11 needs it for the safety levels.
- A `Program` owns its own `VirtualMachine`. `UnitCompile` runs the unit's comptime code in it, under the caller's comptime policy.
- `UnitAddPassSource` adds a file that only the nested comptime sees; its `RegisterPass` calls apply to the unit. Step 12's `--use=lib` is the same thing on the command line.
- The builtins register with `CC_BUILTIN` in `driver.c`; comptime code gets the prototypes by including `<cccc/driver.h>`, which needs a `src/core/std_table.c` row.
- `RunNative` lowers and calls the host compiler as `-c=native` does (`run_native_backend`). `Spawn` wraps `run_argv_env` (`src/core/exec.c`).
- `RunVM`, `RunNative` and `Spawn` are `process` class in `comptime_policy.c`; `UnitAddSource` is `fs`.

### `RunVM` in-process

| Exit path | Handling |
|---|---|
| `main` returns | status returned |
| `exit`, `_Exit`, `quick_exit`, `abort` | the nested VM registers versions that run its handlers, then unwind to `RunVM` with the status (`abort` is 134) |
| VM fault (trap, bad opcode, safety from step 11) | `vm_eval` returns; status 134, message printed |
| host signal in guest code | not caught: a plain run installs no guard, so the crash ends the compile; `isolate` reports it as 128 + signal |

Before nesting works, the per-thread and global state a run sets has to be saved and restored around the nested run, or made per-VM:

| State | Where |
|---|---|
| `cc_running_vm`, `_cccc_unwind_pending`, `abandoned_gils` | `vm.c` globals |
| `t_hold`, `t_callback_frame`, `cccc_slot_saves`, `t_thread_exiting` | `vm.c` thread-locals |
| `active_guard`, `eval_landing` | `host_signal.c` thread-locals |
| `t_locals`, `t_ended_jmp`, `t_adopted` | `pthread.c` thread-locals |
| the caller's GIL | held through the nested run, so the caller's other threads wait |

Signal pending tables (`signal.c`) stay process-wide: a signal goes to the innermost running VM. Not caught in-process: memory corruption (guest pointers are host pointers), threads the guest leaves running, leaked descriptors. `isolate` exists for those.

### `RunVM` isolated

`fork`, run in the child, and pass the status back through `waitpid`; captured output goes to the given paths. The child calls only async-signal-safe code before it starts, because the caller may have threads. A timeout kills the child's process group, as `StepTimeout` does in `build.c`.

## Commits

| # | Commit | Tests |
|---|---|---|
| 0 | `bench_compare` baseline on the tree before step 10 (`799c4558`, run `20261212T124709Z`, cccc geomean 195.4 ms); step 11 measures against it too | — |
| 1 | `VmDebugHooks`; engine moved to `src/core/debug.c`; call sites switched | existing debugger loose tests and smoke scripts unchanged; a smoke check that core objects leave no `debugger_*`, `cc_debug_repl*` or `cc_watch_apply` undefined |
| 2 | Include resolver; `is_url` leaves core | URL include tests (curl build), `__has_include` of a URL, `-m` output without the URL line |
| 3 | Pipeline moved into `driver.c`; `main.c` calls it | `test`, `test_native_loose`, `test_extra` unchanged |
| 4 | `driver.h`, `Unit`/`Program`, in-process `RunVM` | suite: compile and run a source string; each exit path; errors from `UnitCompile` |
| 5 | `isolate`, `RunNative`, `Spawn`, policy rows | suite and loose tests: crash under `isolate`, timeout, native build runs; `test_comptime_policy` |
| 6 | Guide `docs/driver.md`, `docs/README.md` row, CHANGELOG; seam rows removed from PLAN-m1; `bench_compare` against commit 0 (the hooks replace direct calls in the dispatch loop) | `tools/doclinks.c` |

## Open points

- The `--testing=native` harness and `ret_fields_pending` stay until step 13.
- A `Program` runs once: a second `RunVM` returns -1 (its globals keep the first run's values).
- `RunNative` runs `cccc -c=native` on the sources again ([#257](https://github.com/takeiteasy/cccc/issues/257)).
- Comptime expression calls pass string-literal arguments, and read local arrays, outside VM memory ([#256](https://github.com/takeiteasy/cccc/issues/256)); the driver tests build their text inside the comptime function.
