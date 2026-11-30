# Emitting Directives and Attributes

Control what reaches generated output: preprocessor directives, emit blocks and attributes on generated functions.

## What `-c=generated` captures

Preprocessor directives in the primary file's runtime code (outside comptime blocks) are captured verbatim at the top of `-c=generated` output: `#include`, `#define`, `#ifdef`/`#endif` and the rest.

```c
#include <string.h>   // outside comptime: captured automatically

#pragma cccc comptime
// ... generated functions that use strcmp ...
```

| Case | Behaviour |
|---|---|
| Extra input files | Contribute no directives: they are comptime-support modules. Put a directive in an [emit block](#emit-blocks), or a needed header in a `shared` block. |
| Repeated emitted `#include` | Deduplicated; other emitted directives keep source order |
| Plain unconditional directive | Always ahead of every generated declaration |
| Directive in a conditional shell | Keeps its interleaved position; an emptied shell is dropped |
| Header reached only through a `comptime` block | Never replayed: an error names the type. Include it in a `shared` block. |
| Nothing published, no ordinary function | `-c=generated` writes a near-empty file; without it: `input defines no functions or variables` |

Inside comptime blocks auto-capture does not apply, so use an emit block for what must reach the output:

```c
#pragma cccc comptime begin
PublishNode(fn);
#pragma cccc comptime end

#pragma cccc emit begin
#include <platform.h>   // escapes into output
#pragma cccc emit end
```

`--emit-cccc` is unrelated: it keeps CCCC dialect syntax in the output ([coverage.md](coverage.md#attributes)).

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

An emit block works at file scope and inside a comptime block; nesting a block in one of its own kind is an error. A directive between generated declarations keeps its position:

```c
#pragma cccc emit begin
#ifdef _WIN32
#pragma cccc emit end
gen_windows_helpers();
#pragma cccc emit begin
#endif
#pragma cccc emit end
```
 Macros such as `AssertEq` or `Executable` are **not** expanded inside, so use the `__builtin_*` functions directly.

The `@name` attribute spellings work as in ordinary code. `-c=generated` replays the lines as written.

Functions in an emit block may carry `[[cccc::test]]`, `[[cccc::build]]`, `[[cccc::build_target]]`, `[[cccc::test_setup]]` and `[[cccc::test_teardown]]` (or `@test`, `@build`, ...); they register as in normal source:

```c
#pragma cccc emit begin
[[cccc::test]]  void generated_test(void) { }                     // runs under --testing
[[cccc::build]] int generated_build(Builder *ctx) { return 42; }  // runs under --build
#pragma cccc emit end
```

## Attributes on generated functions

`AddAttribute(fn, "...")` accepts any attribute spelling, parsed like source:

```c
@comptime void gen_tests(void) {
    Obj *fn = MakeFunction("my_generated_test", GetType("void"));
    WithFn(fn) { FunctionSetBody(fn, Quote("return;")); }
    PublishNode(fn);
    AddAttribute(fn, "cccc::test(suite=\"generated\", name=\"my test name\", timeout=5000)");
}
gen_tests();
```

```c
AddAttribute(fn, "cccc::build");
AddAttribute(fn, "cccc::build_target(kind=native)");
AddAttribute(fn, "nodiscard(\"check return value\")");
AddAttribute(fn, "__attribute__((noreturn))");
AddAttribute(fn, "@myattr");           // custom attribute handler
```

`MarkAsTest(fn)`, `MarkAsBuild(fn)` and `MarkAsBuildTarget(fn, kind)` are shorthands; use `AddAttribute` for test options or standard attributes.

## Directives while a macro runs

```c
@comptime void gen(void) {
    EmitDirective("#ifdef _WIN32");
    Obj *fn = MakeFunction("win_helper", GetType("int"));
    FunctionSetBody(fn, Quote("return 42;"));
    PublishNode(fn);
    EmitDirective("#endif");
}
```
