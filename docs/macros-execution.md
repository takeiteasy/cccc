# Macro Execution Model

When comptime functions run, and what they can see.

## Execution forms

| Form | Declared as | Runs | Return value |
|---|---|---|---|
| Global generation | `void gen(char *a1, ...)`, called at file scope | Before the main parse | Side effects only; a block splices its declarations into file scope[^block]. Arguments arrive stringified. |
| Call-site expansion | `Node *gen(Node *a1, ...)`, called in code | During macro expansion, after parsing | Replaces the call |
| Custom attribute | `void gen(AttrTarget *t, ...)`, written as an attribute (`[[cccc::name]]`) | During the parse, after the target is built | Ignored; generated declarations are side effects |

## What comptime code can see

Global generation compiles before the main parse. Declarations resolve **on demand**: a name is pulled into the comptime program only when comptime code uses it, directly, through a `Quote` template, or through a lookup such as `GetType("T")`.

| Item | Visible to comptime code |
|---|---|
| Types, tags, enumerators, prototypes, `extern` declarations | From any non-system file in the build |
| Function definitions | By signature; the body is pulled in only if comptime code calls it or takes its address[^body] |
| Uninitialized global object | From the main file, or a file that defines comptime code |
| Initialized global object | Only from the main file, with a literal-only initializer[^snapshot] |
| `#define` macros | Those in force where the comptime code is written, as in C ([Macros](#macros)) |
| System headers (`<locale.h>`) | Only through a `comptime` or `shared` block ([macros-includes.md](macros-includes.md)) |

```c
static const char *g_name = "widget";   // visible: literal initializer
static const int g_max = 64;            // visible

[[cccc::comptime]] Node *gen(void) {
    return MakeIntLiteral((int)strlen(g_name) + g_max);
}
```

A name that is not visible gives `undefined variable`, with a hint at the ways to expose it.

In a [REPL session](repl.md#comptime-functions), comptime code sees the types typed on earlier lines.

### Several input files

What a file-scope call declares belongs to its own input file: the types and typedefs it makes and the prototypes of the functions it generates. Another input does not see them and declares a generated function like any other C function. The definitions still link into one program.

| In `a.c`, a file-scope call generates | In `b.c` |
|---|---|
| `MakeTypedef("MyInt", ...)` | `MyInt` is undefined |
| `MakeFunction("made", ...)` | `int made(void);` is needed before a call |

Generated names follow C linkage. A generated `static` function or variable (`FnSetStatic()`, `GlobalVarSetStatic()`) is private to its input, so each input generates its own `helper` and calls reach their own. Two inputs that each generate an external name stop at link time with `redefinition of 'helper'`. One input cannot generate a name twice: `MakeFunction()` and `GlobalVar()` report `expected unique generated function name` (or `global name`).

Declarations in comptime blocks are shared by every input: one that two inputs write alike, as from a header both include, counts once, and the same one twice in one input is a redeclaration.

A header's comptime functions and variables are shared by every input that includes it. Two inputs may define the same name only with identical text; a different definition stops with `comptime function 'k' is already defined differently at a.c:1` (`comptime variable` for a variable).

Because one definition is shared, the macros it uses must agree. A macro that only some of those inputs define is used; two different definitions stop the build:

```c
/* k.h */
[[cccc::comptime]] Node *k(void) { return MakeIntLiteral(CFG); }
/* a.c */  #define CFG 1     then  #include "k.h"
/* b.c */  #define CFG 2     then  #include "k.h"
// error: comptime function 'k' uses macro 'CFG', defined differently for a.c and b.c
```

### Macros

Comptime code sees each macro as it is where the code is written. Every input has its own macros, so the order of files on the command line makes no difference.

```c
#define SCOPE 64
[[cccc::comptime]] Node *wide(void) { return MakeIntLiteral(SCOPE); }   // 64

#undef SCOPE
#define SCOPE 8
[[cccc::comptime]] Node *narrow(void) { return MakeIntLiteral(SCOPE); } // 8
```

| Macro | Seen by |
|---|---|
| File-scope `#define` | Comptime code written after it, in that file |
| `#define` in a comptime block or comptime-only include | The same, until the file redefines or `#undef`s it. Runtime code does not see it |
| `-D` | Every file |
| `#define` in another input, or in a `--plugin=FILE` | That file only |

A `#define` inside one comptime body stays local to it ([macro isolation](#macro-isolation)).

A header that the comptime pass reads whole (one starting with `#pragma cccc comptime`, or included from a block) shows all of its own macros to the code in it.

## Calling code across files

Comptime code can call an ordinary function declared in a header, provided its definition is **one of the files passed to cccc**:

```c
/* helper.h */  int helper_double(int n);
/* helper.c */  int helper_double(int n) { return n * 2; }
```

```c
#include <cccc/reflection.h>
/* main.c */
#pragma cccc comptime begin
#include "helper.h"
#pragma cccc comptime end

[[cccc::comptime]] void gen(void) {
    Obj *fn = MakeFunction("f", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(helper_double(21))));
}
gen();

int main(void) { return f(); }   // 42, computed at compile time
```

```sh
cccc run main.c helper.c
```

| Callee | Needs |
|---|---|
| Function defined in an input file | Its declaration visible, and the `.c` on the command line |
| Function in a separately compiled object | Not callable: `undefined function in macro bytecode` |
| Host libc / FFI function | A declaration that reaches comptime (explicit prototype, or an include in a `comptime`/`shared` block); a plain `#include` does not route it |

Callees are pulled in transitively. A forwarded body that cannot compile in the isolated comptime context is dropped silently unless comptime code calls it, which is then an error.

## Macro isolation

Each comptime function body gets its own macro table, so a `#define` in one body is invisible to the others:

```c
[[cccc::comptime]] int helper(void) {
#define LOCAL 1
    return LOCAL;
}

[[cccc::comptime]] void generate(void) {
    // LOCAL is not visible here
}
```

Which outer macros a body sees is covered in [Macros](#macros). A macro from a source file never expands inside `reflection.h` itself, so `#define Node int` or `#define GlobalCount 3` leaves the comptime API working; the macro still expands in your own code.

## Comptime calling comptime

Every comptime function has a prototype before any definition, so mutual recursion needs no forward declaration:

```c
[[cccc::comptime]] int is_even(int n) { return n == 0 ? 1 : is_odd(n - 1); }
[[cccc::comptime]] int is_odd(int n)  { return n == 0 ? 0 : is_even(n - 1); }
```

A bodyless `[[cccc::comptime]] int f(void);` is a no-op; if no definition appears, it is the error `comptime function 'f' declared but never defined`. To forward-declare *generated runtime* functions, see [macros-builders.md](macros-builders.md#function-generation).

[^block]: See [macros-global.md](macros-global.md#returning-a-block). A `Node *`-returning call inside a global's scalar initializer is evaluated after the main parse instead; see [macros-global.md](macros-global.md#comptime-in-global-initializers).
[^body]: A definition resolves by signature like a prototype. This holds wherever the definition lives: the main file, another input, or a file reached through a declaration-only header. Unused declarations cost nothing, however large; a struct pulls in exactly the types it names.
[^snapshot]: Comptime code sees a snapshot of the value; writes do not reach the runtime program. A `_Thread_local` global is snapshotted into a thread-local of the comptime program, which keeps its value from one comptime call to the next; a thread the comptime code starts (`--comptime-allow=thread`) gets its own copy, set from the initializer. Use the return value, an out parameter, or [comptime variables](macros-variables.md#comptime-variables). Code built by a file-scope call names the runtime global itself ([macros-builders.md](macros-builders.md#runtime-globals)); a `Quote` template in an expression-position macro cannot name a global the comptime program has copied. A declaration-only `extern` brought in by an include in a `shared` block has no storage in either program, so a template may name it and the linker resolves it. Rationale: [macros-impl.md](macros-impl.md#visibility-of-globals).
