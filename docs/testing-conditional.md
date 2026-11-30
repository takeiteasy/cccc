# Conditional Test Code

Mode predefined macros.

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

