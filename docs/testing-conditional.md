# Conditional Test Code

Mode predefined macros, `@test` directives and the optional-feature build matrix.

## Mode predefined macros

When CCCC starts it defines exactly one of three mutually-exclusive macros
depending on the active mode:

| Macro | Defined when |
|---|---|
| `__CCCC_TEST_MODE__` | `--testing` is active |
| `__CCCC_BUILD_MODE__` | `--build` is active |
| `__CCCC_COMP_MODE__` | Neither (normal compilation) |

Use `#ifdef` / `#ifndef` to branch at compile time:

```c
#ifdef __CCCC_TEST_MODE__
#include "tests/shared_fixtures.h"
#endif
```

## Conditional directives (`@test`)

Any preprocessor directive can be gated on `--testing` mode by prefixing it
with a `@test` route attribute.  When `--testing` is active the route token is
stripped and the directive is processed normally; when it is inactive the
directive is silently skipped.  All three attribute spellings are accepted:

```c
#define @test            TEST_TIMEOUT_MS 5000   // @-prefix
#define [[cccc::test]]   TEST_TIMEOUT_MS 5000   // C23
#define __attribute__((test)) TEST_TIMEOUT_MS 5000 // GNU
```

This extends to `#include`, `#ifdef`, `#ifndef`, `#undef`, and every other
preprocessor directive:

```c
#include @test "tests/shared_fixtures.h"

#define @test TEST_TIMEOUT_MS 5000

#ifdef @test TEST_TIMEOUT_MS
#  define TIMEOUT TEST_TIMEOUT_MS
#endif                              // plain #endif — no route needed
```

When `--testing` is inactive, an `@test #ifdef`/`#ifndef`/`#if` is rewritten
as `#if 0` internally so the conditional stack stays balanced.  A plain
`#endif` (without `@test`) closes it correctly.  The `#else` branch under an
inactive `@test` conditional **runs** normally.

These are the first-class equivalents of the `__CCCC_TEST_MODE__` guard style:

```c
// Old style                            // New style
#ifdef __CCCC_TEST_MODE__               #define @test TEST_TIMEOUT_MS 5000
#define TEST_TIMEOUT_MS 5000
#endif

#ifdef __CCCC_TEST_MODE__               #include @test "tests/shared_fixtures.h"
#include "tests/shared_fixtures.h"
#endif
```
