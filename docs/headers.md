# Headers

How `#include` finds CCCC's bundled standard headers and your project's headers.

## Quick start

```sh
cccc run program.c                                  # <stdio.h>, <stdbool.h>, ... work from any directory
cccc run -I./myproject/include program.c            # project headers still need -I
```

## Search order

For a standard header CCCC knows about:

| Step | Source | Notes |
|---|---|---|
| 1 | User `-I` paths | Always wins, even over a bundled copy |
| 2 | `./include` on disk | Wins over the table when the working directory is the repository root |
| 3 | The embedded table (`src/core/std_table.c`) | Linked into the binary: no filesystem access, no working-directory dependency |

A header CCCC has never heard of (your `"local.h"`) skips steps 2 and 3 and resolves only through `-I`.

A native build compiles against the host's own headers, never CCCC's copies: a `-I` directory that holds CCCC's headers is left off the host compile line. Values that depend on the host (`EILSEQ`, `fpos_t`, `L_tmpnam`, `struct lconv`, the `int_fast` types) are filled in for the host CCCC runs on.

## Owned and known headers

| Class | Headers | Rule |
|---|---|---|
| **Known** | Every C23 standard header and the [POSIX headers](posix.md) | CCCC has an embedded copy |
| **Owned** | `stdarg.h`, `setjmp.h`, `stdbool.h`, `stddef.h`, `stdint.h`, `inttypes.h`, `complex.h`, `stdatomic.h`, `stdckdint.h` | Tied to the VM's ABI and types, so they always resolve to CCCC's copy, whatever the flags |

`#include_next` and `__has_include_next` continue through the `-I` paths. An `#include_next` that finds no further copy of a standard header uses CCCC's bundled one, standing in for the compiler's own header (glibc's `<limits.h>` ends this way).

## Prelude headers

A prelude header is included ahead of every input, as if its `#include` were the
first line, and ahead of a [REPL](repl.md) session.

```sh
cccc run --prelude config.h --prelude-std stdio.h main.c util.c
```

| Option | Includes |
|---|---|
| `--prelude mylib.h` | `#include "mylib.h"` |
| `--prelude '<stdio.h>'` | `#include <stdio.h>` |
| `--prelude-std stdio.h` | `#include <stdio.h>` |
| `-include mylib.h` | the same as `--prelude` |

- The options repeat, in order.
- A quoted header is looked up in the working directory, then on the include
  paths, not beside the input.
- `--emit=preprocessed` shows its contents; `--emit=expanded` and a native build keep the `#include` line, with a
  header found in the working directory written as a full path.
- Prelude headers cannot be combined with `cccc build` or `-fno-preprocess`.

## Related

| Page | Covers |
|---|---|
| [headers-native.md](headers-native.md) | Includes under a native build, URL includes, bundled headers |
