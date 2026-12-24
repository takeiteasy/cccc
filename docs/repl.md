# Interactive REPL

CCCC includes an interactive top-level read-eval-print loop for typing C
declarations and expressions directly at a prompt, distinct from the
breakpoint-time [interactive debugger](debugger.md) (which
inspects an already-running program, not a persistent session of its own).

**Start with:** `cccc repl` (takes no input file).

```bash
$ ./cccc repl
CCCC interactive REPL. Type :help for session commands, :quit to exit.
cccc> int x = 40;
cccc> x + 2
(int) 42
cccc> int square(int n) { return n * n; }
cccc> square(7)
(int) 49
cccc> :quit
```

## Headers and macros

The preprocessor runs on every line and `:load`-ed file, so `#include`,
`#define` and `#if` work as in a source file. `-I`, `-D` and `-U` apply.

```bash
cccc> #include <stdio.h>
cccc> #define N 3
cccc> printf("%d\n", N)
3
(int) 2
```

Some input stays open over several lines, and is one entry:

| Opens | Closes |
|---|---|
| `#if` | `#endif` |
| A block `#pragma cccc` `comptime`, `emit`, `shared`, `suite` or `reader`, or a handler's block [pragma](macros-pragmas.md) | Its `end` |
| `#pragma cccc comptime` on its own, in a `:load`-ed file | The end of the file |
| A line that holds only attributes | The declaration below it |

An error in an entry refuses all of it, so a `:load`-ed file with an include
guard loads whole or not at all. At the prompt `#pragma cccc comptime` on its
own covers nothing after it.

A `#pragma CHECKED_SCOPE` in a `:load`-ed file reaches the end of the file, as
[in a build](checked-pointers-regions.md). The next file and the prompt do not
inherit it.

Errors in a `:load`-ed file name its own lines. A `#line` in it numbers the rest
of its entry only.

`:reload` reads a file on its own, so the file must include and define what it
uses rather than rely on lines typed at the prompt. Its new `#define`s replace
the ones it made before, and a macro it no longer defines is gone. Given a
header, `:reload` re-reads every loaded file that includes it.

The standard library's functions are registered at startup, so a prototype
typed by hand works too.

`-l` libraries load before the first prompt, and an `extern` declaration typed
at the prompt binds to them. A library that fails to load ends the run with
status 1; an `extern` no library defines is an error for that entry.

[Prelude headers](headers.md#prelude-headers) run before the first prompt. A
header that fails ends the run with status 1.

## Passes

[Function passes](macros-passes.md#live-sessions), such as the one in [`<cccc/checked.h>`](checked-pointers.md), run on every function and expression from the line that registers them. `--plugin=NAME` loads a plugin ahead of the first line. `__CCCC_REPL__` is defined, for code that behaves differently at a prompt.

## Comptime functions

`[[cccc::comptime]]` functions and variables can be typed at the prompt,
`:load`-ed or `#include`d, and later lines call them. Include the API once per
session first.

```
cccc> #include <cccc/reflection.h>
cccc> struct P { int x, y; };
cccc> [[cccc::comptime]] Node *members(void) { return MakeIntLiteral(StructMemberCount(GetType("P"))); }
cccc> members()
(long) 2
cccc> [[cccc::comptime]] void make(void) { Obj *f = MakeFunction("answer", GetType("int")); FnSetBody(f, MakeReturn(MakeIntLiteral(42))); }
cccc> make();
cccc> answer()
(int) 42
```

| Case | Behavior |
|---|---|
| Comptime code naming a type | Sees types typed on earlier lines. |
| Comptime code naming a global typed in the session | Reads a copy made from its initializer, as in a build: a later assignment at the prompt does not reach it. Only a constant initializer is copied. |
| Comptime code calling a function typed in the session | Calls a copy taken when the comptime program is built. A later redefinition reaches comptime code once a comptime function or variable is added or changed. |
| `name();` typed at the prompt, `void` function | A file-scope call that generates declarations. |
| `name();` typed at the prompt, any other function | An expression; its value prints. |
| `name();` in a `:load`-ed file or header | A file-scope call, as in a program. |
| Redefinition | Later lines expand the new one; compiled code keeps its old expansion. |
| `:type name()` | Runs the call and prints the type of its result. |
| `int a[size()];`, an attribute handler, a member hook | Runs while the line is parsed, as in a program. |
| A line that fails | Leaves the comptime program as it was. |
| A [syntax macro](macros-syntax.md) or [pragma handler](macros-pragmas.md) typed or `:load`-ed | Applies from its line on, to every later line and `:load`-ed file. A line that fails takes back the ones it defined. |

```bash
cccc> [[cccc::comptime(syntax("forty"))]] Token *forty(TokCursor *c) { return `40`; }
cccc> forty + 2
(int) 42
```

## Warnings

`-W` and `-Werror` apply to each entry and to preludes. `-Werror` refuses an
entry that warns. An entry stops at its first error, so `--max-errors` is not
accepted with `cccc repl`.

## How it works

A single VM instance and a single persistent global scope live for the whole
session:

- **Declarations** (variables, typedefs, structs/unions/enums, functions)
  are parsed against that persistent scope and accumulate for the rest of
  the session, exactly as if you kept typing more source into one
  translation unit. They are compiled *incrementally* -- evaluating a later
  line never re-lays-out or re-generates code for anything declared earlier,
  so runtime mutations (`x = x + 1;`) and any addresses computed by earlier
  lines remain valid.
- **Expressions** are wrapped in a synthetic zero-argument function, compiled
  the same incremental way, executed once on the VM, and their typed result
  is printed (reusing the same execute-on-the-VM approach the compiler uses
  for `[[cccc::comptime]]` macro bodies).
- Each declaration or expression is classified by its first token against the
  live typedef/keyword table, so `a * b` parses as a declaration when `a` is a
  typedef and as an expression otherwise.
- **Several on one line** are separated by `;` and run in order. Only the last
  expression's value prints, and a compile error anywhere refuses the whole
  line: `int n = 6; n *= 7; n` prints `(int) 42`.
- **Multi-line input**: an unterminated brace/paren/bracket (or a trailing
  `\`) prompts for more input (`  ... `) instead of erroring, similar to
  Python or GDB.
- **Error recovery**: a line that fails to parse or type-check prints its
  error and rolls the session back to its state before that line -- it does
  not corrupt subsequent declarations or expressions.
- **Line history/editing** is built in on a terminal (arrow keys, `Ctrl-A`/`Ctrl-E`,
  history with Up/Down, `Ctrl-D` on an empty line to exit). Piped input is read as
  plain lines.

## Session commands

| Command | Description |
|---|---|
| `:help` | Show session commands. |
| `:type <expr>` | Print the type of `<expr>` without evaluating it. |
| `:load <file>` | Read declarations/expressions from `<file>`, one logical unit at a time. |
| `:reload <file>` | Re-read a file loaded with `:load`, or a header it includes, after editing it, redefining the functions that changed. Rules as in [Reloading a file](debugger-edit.md#reloading-a-file). |
| `:quit` | Exit the REPL. With `--watch`, files read by `:load` reload when saved; see [watch.md](watch.md#in-the-repl). |

## Result formatting

Integers, `enum` (printed by value), `bool`, `float`/`double`, pointers (hex),
and `char *`/`char[]` (also printed as a string) are supported. Struct,
union and array results are formatted recursively, field by field,
in an lldb-style multi-line brace form:

```
cccc> struct Point { int x; int y; };
cccc> struct Outer { int id; struct Point pt; char *name; };
cccc> struct Outer o = {7, {1, 2}, "bob"};
cccc> o
(struct Outer) {
  id = 7
  pt = {
    x = 1
    y = 2
  }
  name = 0x1042 "bob"
}
```

Notes on the formatting rules:

- Each level of nesting indents by two spaces.
- A `char[]`/`char *` value prints as a double-quoted, C-escaped string,
  stopping at the first NUL byte (or the array length, whichever comes
  first).
- To keep large results readable, nested aggregates stop expanding past 8
  levels of depth (`{...}`), and arrays stop listing elements past
  32 (`...`).
- Bitfield members print their extracted (sign-extended if signed) integer
  value.
- Every pointer is validated against the VM's live text/data/heap/stack
  segments before being dereferenced (the same check the debugger's memory
  inspection commands use) -- an uninitialized or garbage pointer, including
  one nested inside a struct/union member, prints as a bare hex address
  instead of crashing the REPL.
- `_BitInt` values wider than 64 bits (returned via a multi-word buffer
  rather than a single register) and variably-modified (VLA) results are not
  formatted; both print a placeholder. In practice a VLA-typed result cannot
  occur at the REPL's top level, since a variably modified type at file
  scope is a compile error (see below).

## Defining a variable later

A variable declared `extern`, or without an initializer, can be defined by a
later line. The initializer takes effect when that line runs.

```
cccc> extern int x;
cccc> int get(void) { return x; }
cccc> int x = 5;
cccc> get()
(int) 5
```

A later line can also complete the type, whether an array size or a struct. The
variable keeps its address.

```
cccc> extern int a[];
cccc> int a[3] = {1, 2, 3};
cccc> a[2]
(int) 3
```

The completed variable may be up to 1 MiB.[^unsized]

## Redefining functions

Define a function a second time and later calls run the new body, with no
restart.

```
cccc> int f(int x) { return x + 1; }
cccc> int (*p)(int) = f;
cccc> f(1)
(int) 2
cccc> int f(int x) { return x + 100; }
cccc> f(1)
(int) 101
cccc> p(1)
(int) 101
```

| Case | Behavior |
|---|---|
| Direct call, earlier-compiled caller | Runs the new body. |
| Function pointer taken before the redefinition | Runs the new body; `p == f` stays true. |
| Callback handed to the host (`qsort`, `atexit`, `signal`) | Runs the new body. |
| Frame already executing the old body | Finishes in the old body. |
| Block-scope `static` local | Keeps its value when the new body declares one with the same name and type; others start at their initializer. |
| Different return type, parameters, variadic-ness or `static` | Error; the existing definition is untouched. |
| Variable | Error. |

A failed redefinition (syntax error, type error, signature change) rolls the
session back like any other failing line.

Each call to a redefined function costs one extra jump.[^jump]

The debugger redefines functions of a program stopped under `cccc debug` the same way:
see [Edit and continue](debugger-edit.md).

### Embedding

An embedder drives the same machinery from C:

```c
cc_repl_init(&vm);                       // session without a prompt loop
cc_redefine_function(&vm, "int f(int x) { return x + 100; }");  // 0 on success
long long v;
cc_repl_eval(&vm, "f(1)", &v);           // v == 101
```

`cc_redefine_function` takes declarations only and may be called from inside
running guest code, for example from a registered host function. It is
VM-only.

[^jump]: The original entry point of the first definition stays the address of
    the function. It is overwritten with a jump to the newest body, which is
    how pointers and host callbacks stored earlier follow the redefinition.
    Old bodies stay in the text segment.

[^repl-exit]: With a thread still running, `cc_run_repl` ends the process
    instead of returning.

[^unsized]: Limitation: a larger size is refused, as is completing a
    `_Thread_local` variable or one that a compiled program, rather than a REPL
    or `:load` line, declared incomplete. A redeclaration that gives the size is
    refused on that line; a variable of a struct completed too large is refused
    where it is used
    ([#143](https://github.com/takeiteasy/cccc/issues/143)).

## Threads

Threads started with the `<threads.h>` functions last across the lines of a
session. They run only while:

- the prompt waits for input, or
- an evaluation blocks (`thrd_join`, `thrd_sleep`, `thrd_yield`, a mutex or
  condition wait).

A thread that never blocks holds up the session until it ends. Ending the
session stops the threads still running, as `exit()` does.[^repl-exit]

## Known limitations

- An evaluated *expression* compiles a one-shot wrapper whose code and data
  are given back afterwards, including its string literals, labels and block
  literals, when it only reads program state. It keeps them when it stores
  outside its own locals, calls a function compiled in the session, passes a
  pointer or block to a C function not known to keep none, or returns a
  pointer to the caller. Code and data freed below newer ones are reused by
  later condition breakpoints.
- Only functions can be redefined; redefining a variable is an error (see
  [Redefining functions](#redefining-functions)).
- A line cannot add a `_Thread_local` variable while another thread is running.
- A refused line, a use of a never-defined function included, leaves nothing
  behind: a function it defined from a prototype is only a prototype again.
  Hitting a hard resource limit such as data-segment overflow ends the process.
- `cccc repl` is VM-only: it takes no input file and no output mode
  (`-c`, `-d`, `--emit=preprocessed`, `--emit=expanded`, `--emit=ast`, `--vm-profile`).
