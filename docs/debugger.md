# Debugger

A GDB-like source-level debugger, started with `cccc debug`.

It maps bytecode to source with UTF-8-aware columns, and also provides auto-debug-on-crash and a source-map API. For the read-eval-print loop see [repl.md](repl.md).

## Features

| Feature | Detail |
|---|---|
| Source-level | Shows file, line, column and the source line at each stop |
| Breakpoints | `break 42`, `break test.c:42`, `break main`, `break test.c:helper`, or a raw bytecode offset |
| Conditional breakpoints | `break 22 if x > 5` |
| Watchpoints | `watch <expr\|addr>` (change), `rwatch` (read), `awatch` (either); see [Watchpoints](#watchpoints) |
| Execution control | `step`, `next`, `stepi`, `nexti`, `finish`, `continue` |
| Inspection | Registers, call stack, raw memory, any C expression |
| Edit and continue | [`fix` and `reload`](debugger-edit.md) |

`print <expression>` evaluates a C expression in the selected frame and formats it like the [REPL](repl.md#result-formatting): scalars directly, structs, unions and arrays field by field in lldb-style braces.

```
(cccc-dbg) print arr[i] + 1
arr[i] + 1 = (int) 4
(cccc-dbg) print *p->next
*p->next = (struct node) {
  v = 2
  next = NULL
}
(cccc-dbg) print half(fx)
half(fx) = (double) 1.25
```

The rules for [conditions](#conditions) apply: macros and calls work, and `print x = 5` changes `x`. Breakpoints do not stop in a function it calls. An expression that crashes, such as one that reads through a null pointer, prints an error, and the session goes on. A plain variable name runs no code, so it also works after a host fault. Every address is validated against the live text, data, heap and stack segments first, so a garbage member prints as a bare hex address rather than crashing the session.

### Conditions

A condition is compiled into a small wrapper function the first time its breakpoint hits, then reused (and shared by breakpoints in the same function with the same condition). It supports the full C expression grammar and call ABI, so this works:

```
break 22 if half(fx) > 2.0 && sum_point(pt) == 7
```

| Rule | Detail |
|---|---|
| Evaluation | Assignments and calls run normally and can change program state, including the paused frame's locals |
| Type | The controlling expression must be scalar, as in an `if`; the whole text must be one expression (`x == 1 garbage` is an error) |
| Blocks (`^{ ... }`) | May use the paused frame's locals, copied when evaluated; capturing an array or a `__block` local is an error |
| `__block` locals, VLAs, struct or union parameters | Read as in the source |
| Macros | `#define` macros expand as they stand at the end of the paused function's file, updated by a `reload` (`break 9 if i == SQ(LIMIT)`); a directive or `_Pragma` in the condition cannot change them[^macros] |
| Comptime calls | Expanded each time the condition compiles (its first hit, and again after a `reload`), on top of the paused stack[^comptime] |

### Programs of several files

When files share a name, such as a `static int count` in each, `print`, `watch`, a condition, `return <expr>` and `break <function>` pick in this order:

1. the selected function's own file
2. an external definition in any file
3. another file's `static`, if only one file has it

If several other files have it, the debugger picks none of them: use `break file.c:helper` for a function, or select a frame of the right file. A condition also sees its file's own types and enumerators.

### Before and after `main`

The first stop is in `main`, after the constructors have run, so a breakpoint cannot stop in one. Breakpoints do stop in `atexit` handlers, destructors and the destructors of `tss_create`.

## Commands

| Command | Short | Description |
|---|---|---|
| `continue` | `c` | Run to the next breakpoint or watchpoint |
| `step` | `s` | Run to the next source line, into calls |
| `next` | `n` | Run to the next source line, over calls |
| `stepi`, `nexti` | `si`, `ni` | The same for one VM instruction |
| `finish` | `f` | Run until the selected frame returns to its caller |
| `break <loc>` | `b` | Breakpoint at `<line>`, `<file:line>`, `<func>`, `<file:func>` or `<offset>` |
| `break <loc> if <expr>` | | Conditional breakpoint |
| `watch`, `rwatch`, `awatch` | `w` | Stop at a change, a read or either ([Watchpoints](#watchpoints)) |
| `info watch` | | List watchpoints |
| `delete watch <num>` | | Delete a watchpoint |
| `delete <num>` | `d` | Delete a breakpoint |
| `list` | `l` | List breakpoints |
| `backtrace` | `bt` | Frames, innermost first |
| `frame [n]`, `up`, `down` | `fr` | Select a frame |
| `return [-n] [expr]` | | Pop the selected frame as if it returned `expr` |
| `restart [-n]` | | Re-enter the selected frame's function |
| `fix <function>` | | Replace a function ([debugger-edit.md](debugger-edit.md)) |
| `reload <file>` | | Re-read a source file ([debugger-edit.md](debugger-edit.md#reloading-a-file)) |
| `registers` | `r` | Print registers |
| `stack [count]` | `st` | Top `count` stack entries (default 10) |
| `disasm` | `dis` | Disassemble the current instruction |
| `memory <addr>` | `m` | Inspect memory |
| `print <expr>` | `p` | Print a value; `print 0x<address>` shows 8 bytes of memory |
| `help` | `h`, `?` | Help |
| `quit` | `q` | Exit and terminate the program |

### Stepping

`step` stops in a called function once its parameters are set, and in the caller when the function returns. Both commands pass over signal handlers and the run-time helpers of cccc's own headers, and stop early at a breakpoint or watchpoint on the way. A loop written on one line counts as one line.

## Watchpoints

`watch x` stops at every change of `x`, whatever makes it: an assignment, a pointer, a struct copy, an atomic or a library function. The report names the line that made the change; the program is paused just after it.

```
(cccc-dbg) watch total
Watchpoint #0 (write) set at 0x14b603f90 (total)
(cccc-dbg) continue
Watchpoint #0 hit
Type:       write watchpoint (write access)
Expression: total
Old value:  (int) 0
New value:  (int) 19
Hit count:  1
Location:   sum.c:7
```

| Command | Stops at |
|---|---|
| `watch` | A change of the value. Storing the value it already has is not one |
| `rwatch` | A read |
| `awatch` | A read or a store, also of the same value |

It takes any expression with an address, such as `watch arr[i]` or `watch p->next->v`. The address is worked out once, so a later change of `i` or `p` does not move it. A bit-field has no address to watch, and memory outside the paused thread and the heap, such as another thread's local or `errno`, can be printed but not watched.

Reads count when the program's own code makes them, or `memcpy`, `memmove`, `memcmp` and the common `str...` functions. A read inside another library function, such as `printf("%s", buf)`, is not seen.

A watchpoint on a local ends with its function. The program stops in the caller and the watchpoint is deleted. At the end of `main` or of a thread it goes with a note only. Recursive calls have locals of their own, which it does not watch.

The program runs slower while a watchpoint exists: about 2 times for a scalar, and 3 times or more for an object over 64 bytes.

## Call frames

`bt` lists frames, `frame n`, `up` and `down` select one, and `print` reads that frame's locals.

```
(cccc-dbg) bt
*#0  leaf at dbg.c:6
 #1  mid at dbg.c:10
 #2  main at dbg.c:13
(cccc-dbg) up
*#1  mid at dbg.c:10
(cccc-dbg) print t
t = (int) 5
```

`finish`, `return` and `restart` act on the selected frame. After `up`, `finish` runs until that caller returns. A breakpoint on the way stops first, and other threads run without stopping. `finish` in `main`, or in a thread's first function, runs to its end.

`return` and `restart` stop again at the resulting pc.

| Command | Effect |
|---|---|
| `return 7` | Pops the frame and every frame inside it; the caller sees `7`, converted to the return type. `expr` is evaluated in the frame's scope and may use macros and call comptime functions, as a condition does. |
| `return` | Pops the frame and leaves the return registers as they are |
| `restart` | Pops the frames inside the selected one and re-enters its function with its original arguments. Needs `cccc debug`[^snapshot] |
| `return -n`, `restart -n` | As above, without running `cleanup` handlers |

Popping frames runs the `cleanup` handlers they still owe, innermost frame first and latest declared first, as the frames' own exits would.[^cleanup] A variable owes its handler from the end of its initializer to scope exit; `restart` runs the restarted frame's handlers too. If a handler fails, the command is rejected and the program stays paused.

<!-- attr-ns: ok -->
```
(cccc-dbg) return -n 0    # pop leaf() without releasing what it holds
warning: skipped [[cleanup]] handlers in leaf
```

`break <function>`, a breakpoint on a function's first line and `restart` stop just after the function's frame is set up, so its parameters have their values. `return` there leaves the function before its body runs:

```
(cccc-dbg) break leaf
(cccc-dbg) continue
(cccc-dbg) return 0       # leaf() yields 0 without running
```

| Limit | |
|---|---|
| Side effects of popped frames (output, heap and global writes) | Stay |
| A frame that replaced its caller by a tail call | Appears once |
| Frames | Stop at the root of the run: `main`, a function a library calls back or a signal handler. `finish` there goes on to the code that called the library |
| A library call that writes while another thread runs | The change can be reported at the other thread's line |
| After a host signal | The debugger is inspection-only; both commands are rejected |

## Example session

Each stop also prints the registers and the next VM instruction, left out here.

```
$ cccc debug sum.c
At sum.c:10:14
    10:     int x = 3;
(cccc-dbg) break square if n > 3
Breakpoint #0 set at PC 164
(cccc-dbg) continue
Breakpoint hit at PC 164
At sum.c:6:5
     6:     return n * n;
(cccc-dbg) print n
n = (int) 4
(cccc-dbg) finish
At sum.c:11:26
    11:     int y = square(x + 1);
(cccc-dbg) next
At sum.c:12:5
    12:     total = x + y;
(cccc-dbg) next
At sum.c:13:5
    13:     printf("%d\n", total);
(cccc-dbg) print total
total = (int) 19
(cccc-dbg) continue
19
```

## More

| Page | Covers |
|---|---|
| [debugger-edit.md](debugger-edit.md) | `fix` and `reload` |
| [debugger-crash.md](debugger-crash.md) | Programmatic break-in, auto-debug-on-crash and host backtraces |
| [debugger-source-map.md](debugger-source-map.md) | The source-map API for IDEs and embedders |

[^snapshot]: Under `cccc debug` every function entry copies the argument registers (about 200 bytes), so `restart` never depends on parameters the body has since overwritten. Sessions that enabled the debugger only for crash trapping take no snapshots.
[^cleanup]: The compiler records, per function, the code ranges in which each cleanup variable is live, and the debugger looks up the pc each popped frame resumes at. A frame paused inside one of its own handlers does not run that handler, or any that ran before it, again.
[^macros]: A macro the file `#undef`s before its end is not available. A function typed in a REPL session sees the session's macros.
[^comptime]: The comptime code is generated above the paused program, runs with the debugger off, and is given back before the wrapper is compiled. A condition that calls comptime code keeps its wrapper above the live code rather than moving it into a reclaimed gap, so the comptime code runs once per compile.
