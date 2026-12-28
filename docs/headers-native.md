# Headers Under Native Output

How `#include` behaves when a native build, `--emit=expanded` or `--emit=lowered` emit C for a host compiler.

## What gets replayed

CCCC re-emits the source's top-level `#include` lines into the generated C and forwards the flags a host compiler needs to find them (`-I` for the source's directory, the SDK search path).

| Mode | Includes replayed from |
|---|---|
| A native build, `--emit=expanded` | Every input file |
| `--emit=lowered` | The primary input only[^generated] |

| Situation | Result |
|---|---|
| `#include` inside a function body | Stays in place; never hoisted to file scope |
| User `-I` directory that holds CCCC's bundled headers | Left off the host compile line, so the host's real headers win |
| `--std=` | Only probes the flag spelling; output is a fixed GNU C11 floor ([native.md](native.md)) |
| Header reached through a chain of ordinary `#include`s | Treated as captured however long the chain |
| `extern inline __attribute__((gnu_inline))` function called from a user header | Also gets a weak out-of-line definition; private to its file when the C library has a function of that name |
| Function an input declares before a replayed `#include`, called by that header's bodies | Prototyped ahead of the `#include` |
| Header with code or macros it uses inside `#ifdef __CCCC__`, or another conditional that names `__CCCC__` | Not replayed: the host would take the other branch. Its types and functions come from the generated C.[^guard] |
| Header that includes a `<cccc/...>` header only inside `#ifdef __CCCC__` or `#if __has_include(<cccc/...>)` | Replayed |
| Header that includes a CCCC-only header or uses a comptime block | Not replayed; its types and functions come from the generated C |

A comptime-generated declaration must use a type from a header that is captured into the output. An include in a `shared` block qualifies; one in a `comptime` block does not, and `--emit=lowered` reports an error rather than write C nothing declares the type in. See [macros-emit.md](macros-emit.md#what---emitlowered-captures).

### Single-header libraries

An included file that supplies function bodies (a `.c` amalgamation, or a header using an `#define FOO_IMPLEMENTATION` idiom) already provides them; nothing is serialized on top of the replayed `#include`. When several inputs include the same library, one line survives, placed so every input's configuration macro is in effect.[^impl]

### Statics in a header

Each input has its own copy of a header's `static` objects, as in the VM. The output keeps the replayed header's definition for one input and prints a renamed copy (`h__cccc_dup0`) for each other input, with the same initializer. A header `static` function that uses such an object, or has a `static` local, gets its own renamed copy per input too; one that uses no static state stays the single replayed copy.

Two different headers that define a `static` of the same name can be included by different inputs. The output wraps the later header's replayed `#include` in `#define h h__cccc_dup0` and `#undef h`, so its definition takes the new name. A struct member, label or parameter of that name inside the header is renamed too, and a use of that member outside the header then fails in the host compiler.

## Headers that call back into your code

A header configured by macros can call your functions or statics from its bodies:

```c
static void my_log(const char *m) { /* ... */ }
#define LIB_LOG(s) my_log(s)
#include "lib_impl.h"      // bodies expand LIB_LOG(...)
```

The output prints a prototype for each such function or static just before the `#include`, with the types it names:

| Signature names | Printed ahead of the `#include` |
|---|---|
| Pointer to a tagged `struct`/`union` | `struct P;` |
| A `struct`/`union`/`enum`, or a typedef of one, by value | Its full definition |
| A typedef of your own (`typedef int my_t;`) | The typedef |
| A typedef an earlier replayed header supplies (`size_t`) | Nothing |
| `size_t` and siblings via another standard header | `#include <stddef.h>` |

A `static` whose signature names a type that cannot be declared yet (a type the replayed header itself declares, a function-local type, a `_BitInt` wider than 128 bits) is an error naming the function and header. A non-static one is left to the host compiler's diagnostic.

## URL includes

A URL `#include`/`#embed` needs a curl build ([install.md](install.md)) and `--allow-url` to download; cached URLs resolve without it. Downloads go to `--url-cache-dir` (default `$TMPDIR/.cccc`).

| Mode | What happens |
|---|---|
| A native build | The cache directory is passed to the host compiler (`-idirafter`); a top-level URL include is rewritten to the cached absolute path |
| `--emit=expanded`, `--emit=lowered` | The output starts with a comment naming the `-idirafter <cache-dir>` flag to add |
| `#embed` | Bytes are spliced in at parse time; the directive is dropped |

A URL `#include` or `#embed` cannot be in an [emit block](macros-emit.md#emit-blocks).

Saved output that includes a cached path only works while that cache entry exists, so it breaks across machines or after `--url-cache-clear`.

## Bundled headers

cccc's own headers sit under `cccc/` and are included like any other header; a file includes the ones it uses.

| Header | For | Include with |
|---|---|---|
| `<cccc/reflection.h>` | comptime code (umbrella over the `<cccc/comptime/*.h>` parts) | `#include <cccc/reflection.h>` |
| `<cccc/testing.h>` | `Assert*` macros | `#include <cccc/testing.h>` |
| `<cccc/building.h>` | `Builder` and the build API | `#include <cccc/building.h>` |
| `<cccc/driver.h>` | the driver API | `#include <cccc/driver.h>` |
| `<cccc/checked.h>` | [checked pointers](checked-pointers.md) | `#include <cccc/checked.h>` |
| `<cccc/borrow.h>` | [the borrow checker](borrow.md) | `#include <cccc/borrow.h>` |
| `<cccc/ownership.h>` | `@owned`, `@nullable` and `@unsafe`, which the two above include | `#include <cccc/ownership.h>` |
| `<cccc/operators.h>` | [operators on structs](operators.md), [custom operators](macros-operators.md) and `<=>` | `#include <cccc/operators.h>` |

A header is read from disk (`-I`, then `./include`) and otherwise from the binary itself, so a copied `cccc` works anywhere. Editing a header on disk takes effect without a rebuild. A plain `#include <cccc/reflection.h>` outside comptime is an error, because its builtins only run at compile time. Macros from a source file never expand inside these headers.

[^guard]: `__has_include(<cccc/...>)`, `__has_c_attribute(cccc::...)` and macros defined inside such a conditional count too. A macro defined only for *other* compilers (`#ifndef __CCCC__`, `#define HOST`) does not, so a later `#ifdef HOST` in a replayed header still differs. `--emit=lowered` keeps the `#include`.
[^generated]: Other inputs under `--emit=lowered` are comptime-support modules whose runtime code never reaches the output. Put a directive in an emit block, or an include in a `shared` block, to opt it in.
[^impl]: Details, and the host-layout rule for self-hosting: [native-impl.md](native-impl.md#replayed-includes).
