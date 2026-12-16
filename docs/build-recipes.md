# Build Entry and Recipes

How the build entry is found, and recipes embedded in a program file.

## The build entry

`cccc build` runs one of two things, in this order:

1. **`@build` factories.** If the file has any, they own the build: the
   `@build("default")` ones run, or the ones named after the file (`cccc build build.c app`). With
   none marked default and no name given, the build fails and lists the
   factories. `main()` stays the program's and is never called.
2. **`main`.** A file with no factories is a build script: its plain
   `int main(int argc, char **argv)` is the entry. It gets the build context
   from `BuildNew` and returns non-zero to fail the build.

```c
int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    BuildTarget *t = Executable(ctx, "app");
    AddSource(t, "app.c");
    return BuildDefault(ctx);
}
```

`@build` takes the C23, GNU and `@` spellings of any `cccc` attribute; see
[Discoverable factory functions](build-targets.md#discoverable-factory-functions).

## Build recipes in a program file

A build script does not need its own file. A single `.c` that defines
`main()`, `[[cccc::test]]` functions and `@build` factories works as each
command suggests:

```c
@build("default")
BuildTarget *demo(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "demo");
    AddSource(t, "demo.c");
    return t;
}

int main(void) {
    return 0;
}
```

| Command | Behaviour |
|---|---|
| `cccc run demo.c` | Runs `main()` on the VM. The factory compiles but is never invoked. |
| `cccc demo.c -o demo` | Native binary of `main()`. `@build` bodies are never emitted ([native.md](native.md)). |
| `cccc build demo.c` | Runs the default factory. `main()` is ignored. |

`building.h` (the `Builder`/`BuildTarget` types and every `Build*`/`Executable`/
etc. macro) is injected under `cccc build`, and whenever the file's own source
carries a `@build` attribute. A file with neither sees none of `building.h`'s
names, so an ordinary program is free to define its own `Build`/`Executable`.
The scan only looks at the file's own text: an attribute produced by macro
expansion or written in an `#include`d header needs `cccc build`.

## Mode predefined macros

When CCCC starts it defines exactly one of three mutually-exclusive macros
depending on the active mode:

| Macro | Defined when |
|---|---|
| `__CCCC_BUILD_MODE__` | `cccc build` is running |
| `__CCCC_TEST_MODE__` | `cccc --testing` is running |
| `__CCCC_COMP_MODE__` | Neither `cccc build` nor `cccc --testing` (every other command) |

Use `#ifdef` / `#ifndef` to branch on these at compile time:

```c
#ifdef __CCCC_BUILD_MODE__
#include "build/extra_targets.h"
#endif
```

## Conditional directives

`__CCCC_BUILD_MODE__` is defined under `cccc build`. Guard any directive on it:

```c
#ifdef __CCCC_BUILD_MODE__
#  include "build/extra_targets.h"
#  define BUILD_JOBS 8
#endif
```

Use it to split large build scripts across multiple files without polluting
normal compilation, and to define build-only constants cleanly.
