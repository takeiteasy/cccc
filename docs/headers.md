# Headers

How `#include` finds CCCC's bundled standard headers and your project's headers.

## Quick start

```sh
cccc program.c                                  # <stdio.h>, <stdbool.h>, ... work from any directory
cccc -I./myproject/include program.c            # project headers still need -I
```

## Search order

For a standard header CCCC knows about:

| Step | Source | Notes |
|---|---|---|
| 1 | User `-I` paths | Always wins, even over a bundled copy |
| 2 | The embedded table (`src/std_table.c`) | Linked into the binary: no filesystem access, no working-directory dependency |
| 3 | `./include` on disk | Fallback for a header with no table row |

A header CCCC has never heard of (your `"local.h"`) skips steps 2 and 3 and resolves only through `-I`.

## Owned and known headers

| Class | Headers | Rule |
|---|---|---|
| **Known** | Roughly every C standard header plus some POSIX ones | CCCC has an embedded copy |
| **Owned** | `stdarg.h`, `setjmp.h`, `stdbool.h`, `stddef.h`, `stdint.h`, `inttypes.h`, `complex.h`, `stdatomic.h`, `stdckdint.h` | Tied to the VM's ABI and types, so they always resolve to CCCC's copy, whatever the flags |

`#include_next` and `__has_include_next` continue through the `-I` paths. An `#include_next` that finds no further copy of a standard header uses CCCC's bundled one, standing in for the compiler's own header (glibc's `<limits.h>` ends this way).

## Related

| Page | Covers |
|---|---|
| [headers-native.md](headers-native.md) | Includes under `-c=native`, URL includes, bundled headers |
