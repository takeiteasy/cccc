# Emitting Directives and Attributes

Control what reaches generated output: preprocessor directives, emit blocks and attributes on generated functions.

## What `--emit=lowered` captures

Preprocessor directives in the primary file's runtime code (outside comptime blocks) are captured verbatim at the top of `--emit=lowered` output: `#include`, `#define`, `#ifdef`/`#endif` and the rest.

```c
#include <string.h>   // outside comptime: captured automatically

#pragma cccc comptime
// ... generated functions that use strcmp ...
```

| Case | Behaviour |
|---|---|
| `#if` that names `__CCCC__`, or a macro defined under one | Left out, since cccc has already decided it; the lines of the branch it took stay |
| Extra input files | Contribute no directives: they are comptime-support modules. Put a directive in an [emit block](#emit-blocks), or a needed header in a `shared` block. |
| Repeated emitted `#include` | Deduplicated; other emitted directives keep source order |
| Plain unconditional directive | Always ahead of every generated declaration |
| Directive in a conditional shell | Keeps its interleaved position; an emptied shell is dropped |
| Header reached only through a `comptime` block | Never replayed: an error names the type. Include it in a `shared` block. |
| Nothing published, no ordinary function | `--emit=lowered` writes a near-empty file; without it: `input defines no functions or variables` |

Inside comptime blocks auto-capture does not apply, so use an emit block for what must reach the output:

```c
#pragma cccc comptime begin
PublishNode(fn);
#pragma cccc comptime end

#pragma cccc emit begin
#include <platform.h>   // escapes into output
#pragma cccc emit end
```

The structs, typedefs and enums that generated code uses are declared before it, wherever they come from, unless an `#include` in the output or an [emit block](#emit-blocks) has them:

```c
typedef unsigned Num;   // printed if a generated function uses Num
```

A type that depends on an emit block inside an `#if` must not be used by generated code before the block with the `#endif`: it is printed above both blocks. <!-- TODO(#722) -->

## Emit blocks

Raw directives, plus ordinary declarations that are compiled into the runtime program *and* copied to the output. Directives in the block are recorded, not run:

```c
#pragma cccc emit begin
#include <string.h>
#ifdef _WIN32
#define CCCC_PLATFORM_WINDOWS 1
#endif
int win_init(void);            // compiled and emitted
#pragma cccc emit end
```

An emit block works at file scope and inside a comptime block; nesting a block in one of its own kind is an error. A URL `#include` or `#embed` in a block is an error, because the block never fetches it; write it outside the block. Directives may stand inside a function or struct body.

In a native build the host compiler evaluates a conditional of the block:

| In a guard, natively | Effect |
|---|---|
| `#include`, `#define`, `#pragma` | Applies only if the guard holds. The guard sees `-D` options and the host's own macros, not `__CCCC__`. |
| A declaration | Always compiled, as in the VM |
| A directive, when the `#endif` is in a later block | Always applies |

The text is copied, so a block meant for `--emit=lowered` spells attributes for the host compiler: `__attribute__((packed))`, not `@packed` or `[[cccc::packed]]`. <!-- TODO(#558) -->

`--emit=lowered` replays the lines in the order written, without their indentation. What a file-scope call generates stays between the blocks around the call:

```c
#pragma cccc emit begin
#ifdef _WIN32
#pragma cccc emit end
gen_windows_helpers();
#pragma cccc emit begin
#endif
#pragma cccc emit end
```

Structs, typedefs and enums that a block names but does not define are printed just before it. They go before an `#if` around it, unless they need an `#include` or another block inside that `#if`:

```c
typedef struct { int x; } P;                  // printed too

#pragma cccc emit begin
int get(P *p) { return p->x; }
#pragma cccc emit end
```

Types from an `#include` in the output are not printed again. If you compile the output together with your own copy of such a type, it is defined twice: put the type in a header and include that. Functions and variables from outside the block are not declared. <!-- TODO(#719) -->

A block in a header reaches the output once. If the host compiler reads that header through an `#include` in the output, the block's own text is not printed again. A block it cannot see there, because the header puts it inside `#ifdef __CCCC__`, is printed:

```c
// part.h
#ifdef __CCCC__
#pragma cccc emit begin
int helper(int a) { return a + 1; }   // printed below #include "part.h"
#pragma cccc emit end
#endif
```

A header that also defines `helper` for other compilers, in an `#else`, conflicts with the printed one: the host compiler reports a redefinition.

Macros such as `AssertEq` or `Executable` are **not** expanded inside, so use the `__builtin_*` functions directly.

Functions in an emit block may carry `[[cccc::test]]`, `[[cccc::build]]`, `[[cccc::test_setup]]` and `[[cccc::test_teardown]]`; they register as in normal source:

```c
#pragma cccc emit begin
[[cccc::test]]  void generated_test(void) { }                     // runs under cccc --testing
@build("default") BuildTarget *generated_build(Builder *ctx) { return 0; }  // a factory under cccc build
#pragma cccc emit end
```

## Attributes on generated functions

`AddAttribute(fn, "...")` accepts any attribute spelling, parsed like source:

```c
[[cccc::comptime]] void gen_tests(void) {
    Obj *fn = MakeFunction("my_generated_test", GetType("void"));
    WithFn(fn) { FnSetBody(fn, Quote("return;")); }
    PublishNode(fn);
    AddAttribute(fn, "cccc::test(suite=\"generated\", name=\"my test name\", timeout=5000)");
}
gen_tests();
```

```c
AddAttribute(fn, "cccc::build");
AddAttribute(fn, "cccc::build(\"default\")");
AddAttribute(fn, "nodiscard(\"check return value\")");
AddAttribute(fn, "__attribute__((noreturn))");
AddAttribute(fn, "gnu::weak");                        // one copy when several files generate it
AddAttribute(fn, "cccc::operator(\"==\")");            // `==` for its operands, with <cccc/operators.h>
AddAttribute(fn, "__attribute__((myattr))");           // custom attribute handler
```

Add the parameters before an operator, and call `AddAttribute` outside `WithFn`.

`MarkAsTest(fn)` and `MarkAsBuild(fn)` are shorthands; use `AddAttribute` for the default build factory, test options or standard attributes (`AddAttribute(fn, "cccc::build(\"default\")")`).

## Directives while a macro runs

```c
[[cccc::comptime]] void gen(void) {
    EmitDirective("#ifdef _WIN32");
    Obj *fn = MakeFunction("win_helper", GetType("int"));
    FnSetBody(fn, Quote("return 42;"));
    PublishNode(fn);
    EmitDirective("#endif");
}
```
