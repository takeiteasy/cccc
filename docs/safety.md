# Safety

Runtime detection of common C bugs in the VM, from no overhead to maximum checking.

```sh
./cccc run -2 program.c                       # a level
./cccc run -1 --safety=cfi,uaf program.c      # a level plus detectors
./cccc run --safety=bounds,-leaks program.c   # -name removes one
```

The [borrow checker](borrow.md) finds use after free, double free and leaks when compiling, on paths that never run. [Checked pointers](checked-pointers.md) add bounds checks to native builds too.

The checks on this page run in the VM only. A native build carries none of them; the command prints a warning and drops the options.

## Levels

Each level adds detectors and cost. `-2` suits development and testing.

| Level | Overhead | Use when |
|---|---|---|
| `-0` | none | Validated code that needs full speed |
| `-1` | small | A cheap safety net |
| `-2` | moderate | Development and testing |
| `-3` | high | Debugging corruption |

`-1` and up also turn on the [VM heap](vm-heap.md). A level replaces the detectors chosen before it on the command line; `--safety=` adds to it.

## Detectors

| `--safety=` name | From | Catches | Page |
|---|---|---|---|
| `overflow` | `-1` | Signed integer overflow, division by zero | [safety-overflow.md](safety-overflow.md) |
| `format` | `-1` | `printf`-family calls whose format and arguments disagree | [safety-overflow.md](safety-overflow.md#format-strings) |
| `stack-canaries` | `-1` | A stack buffer overrun that reaches the frame's canary | [safety-dangling.md](safety-dangling.md#stack-canaries) |
| `heap-canaries` | `-1` | A heap buffer overrun or underrun, found at `free` | [safety-memory.md](safety-memory.md#heap-canaries) |
| `leaks` | `-1` | Heap blocks still allocated at exit | [safety-memory.md](safety-memory.md#leaks) |
| `bounds` | `-2` | Array and pointer accesses past an object's size | [safety-bounds.md](safety-bounds.md) |
| `uaf` | `-2` | Use after free, double free | [safety-memory.md](safety-memory.md#use-after-free) |
| `types` | `-2` | Reading memory as a type other than the one stored | [safety-type-checks.md](safety-type-checks.md#effective-types) |
| `uninit` | `-2` | Reading a local that was never written | [safety-type-checks.md](safety-type-checks.md#uninitialised-reads) |
| `poison` | `-2` | Fills new heap memory with `0xCD` and freed memory with `0xDD` | [safety-memory.md](safety-memory.md#poisoning) |
| `dangling` | `-3` | A pointer to a local used after its frame returned or its block ended | [safety-dangling.md](safety-dangling.md#dangling-pointers) |
| `alignment` | `-3` | Misaligned loads and stores | [safety-bounds.md](safety-bounds.md#alignment) |
| `provenance` | `-3` | Pointer arithmetic that leaves its origin object | [safety-bounds.md](safety-bounds.md#provenance) |
| `arith` | `-3` | Invalid pointer arithmetic | [safety-bounds.md](safety-bounds.md#provenance) |
| `stack` | `-3` | Stack use above 75% | [safety-dangling.md](safety-dangling.md#stack-use) |
| `stack-errors` | `-3` | Makes the stack-use warning an error | [safety-dangling.md](safety-dangling.md#stack-use) |
| `random-canaries` | `-3` | A fresh random canary value per run | [safety-dangling.md](safety-dangling.md#stack-canaries) |
| `tagging` | `-3` | Use after free, with freed blocks never reused | [safety-memory.md](safety-memory.md#tagging) |
| `cfi` | `-3` | An overwritten return address | [safety-dangling.md](safety-dangling.md#control-flow-integrity) |
| `pointers` | | A group: `bounds`, `uaf` and `types` | |

A violation prints a report and ends the program with status 255. With a terminal attached, [debug-on-crash](debugger-crash.md#auto-debug-on-crash) stops at the faulting instruction instead.

### Where an error ends the program

A runtime error (a violation, a trap, a division by zero) ends the whole program wherever it happens:

| The error is in | What happens |
|---|---|
| `main` or a function it calls | The program ends |
| A library callback (`qsort`, `call_once`) | The library call finishes without calling back again, then the program ends |
| A thread | The program ends, even while `main` is blocked |
| A constructor | `main` does not run |
| An `atexit` handler or destructor | The remaining ones still run |

In each case the remaining `atexit` handlers and destructors run first, and the status is 255. In [test mode](testing-negative.md#runtime-errors) only the running test fails, and in the [REPL](repl.md) only the evaluation.

## Smoke-testing before a compile

`--test-run[=LEVEL]` runs the program once under the VM and builds the native binary only if it ran clean. `LEVEL` is `none`, `basic`, `standard`, `max` or `0` to `3`, and defaults to `max`.

```sh
./cccc --test-run=2 -o app main.c
```

| Outcome | Result |
|---|---|
| Exit 255 (a violation), a signal, or a timeout | No binary; the command fails |
| Any other exit status | The binary is built |

The run is capped by `--test-timeout` (30 seconds by default). `--test-run` cannot be combined with `repl`, `build`, `--testing` or the output modes (`-d`, `--emit=preprocessed`, `--emit=expanded`, `--emit=ast`, `-j`, `--emit=decls`).

## Configuring from source

`#pragma cccc config(...)` sets safety options for a file:

```c
#pragma cccc config(safety = 2)
#pragma cccc config(bounds, tagging = false)
```

| Key | Value |
|---|---|
| `safety` | `0` to `3` |
| A detector name, with `_` for `-` (`stack_canaries`) | `true`, `false` or bare for `true` |

The last write to a key wins. An explicit `-N` or `--safety=` on the command line overrides the pragma for that setting. In a native build and `--emit=expanded` the pragma changes nothing and warns under `-Wignored-features`. An unknown key is an error.

## Pages

| Page | Covers |
|---|---|
| [safety-memory.md](safety-memory.md) | Heap canaries, poisoning, leaks, use after free, tagging |
| [safety-bounds.md](safety-bounds.md) | Bounds, alignment, provenance, invalid arithmetic |
| [safety-type-checks.md](safety-type-checks.md) | Effective types, uninitialised reads |
| [safety-overflow.md](safety-overflow.md) | Integer overflow, format strings |
| [safety-dangling.md](safety-dangling.md) | Stack canaries, dangling pointers, stack use, CFI |
| [safety-threads.md](safety-threads.md) | Safety with threads, `-fthread-safety`, floating-point traps |
| [vm-opcodes-safety.md](vm-opcodes-safety.md) | The safety opcodes |
