# Pragma Handlers

A pragma handler is a comptime function that turns `#pragma ns name ...` into
C. It receives the tokens of the line and returns the tokens that replace it,
usually as a [token quote](macros-quoting.md#token-quotes).

````c
// clang-format off
[[cccc::comptime(pragma("demo", "getter"))]]
Token *getter(TokCursor *args) {
    Token *name  = TokExpectIdent(args);
    Token *value = TokRest(args);
    return `int ${name}(void) { return ${value}; }`;
}

#pragma demo getter answer 6 * 7

int n(void) { return answer(); }
````

## Registering

| Registration | Handles | Signature |
|---|---|---|
| `[[cccc::comptime(pragma("ns", "name"))]]` | `#pragma ns name` | see below |
| `[[cccc::comptime(pragma("name"))]]` | `#pragma cccc name` | see below |

The number of parameters picks the form:

| Form | Signature | Used as |
|---|---|---|
| Line | `Token *f(TokCursor *args)` | `#pragma ns name args...` |
| Block | `Token *f(TokCursor *args, Token *body)` | `#pragma ns name begin args...` ... `#pragma ns name end` |

One function may register several pragmas. Each pragma has one handler.

`GCC`, `clang`, `STDC`, `omp`, `once`, `pack`, `macro` and `comptime` are not
available as namespaces, and the built-in [`#pragma cccc` names](#built-in-pragmas)
cannot be redefined.

## Arguments and body

`args` is a [cursor](macros-syntax.md#cursor-form) over the rest of the line.
The tokens are not macro-expanded, and a failed `TokExpect*` is an error.

`body` holds the preprocessed tokens between `begin` and `end`, and is `NULL`
for an empty block. The handler's result replaces the whole block, so return
`body` to keep it.

````c
// clang-format off
[[cccc::comptime(pragma("demo", "twice"))]]
Token *twice(TokCursor *args, Token *body) {
    return `${body} ${body}`;
}

void count(int *n) {
#pragma demo twice begin
    (*n)++;
#pragma demo twice end
}
````

Blocks nest. `end` is in the same file as its `begin`, with balanced brackets
between them.

## Where they work

A pragma works at file scope and in a function body. Output is macro-expanded
and rescanned, and `TokToplevel` hoists tokens to file scope, as for
[syntax macros](macros-syntax.md#output). Handlers run before the parse, so
they see no types and cannot `#define` or affect `#if`.

`_Pragma("ns name ...")` reaches a line handler, including from a `#define` or
from another handler's output. A block needs the directive form.

## Order and scope

A handler applies from its definition onward, per input file, including through
headers. Comptime function bodies ignore handled pragmas.

| Pragma with no handler at that point | Result |
|---|---|
| `#pragma cccc ...` | Error |
| Namespace that has a handler anywhere in the input | Error |
| Any other namespace | `-Wcpp` warning, line ignored |

## Output modes

| Mode | Pragma uses |
|---|---|
| `-E` | Printed as written |
| `-m`, `-c=native` | Replaced by the handler's output |
| `-c=generated` | Holds only generated definitions, not the output that replaces a use |
| `--no-comptime` | Error |

## Built-in pragmas

| Pragma | See |
|---|---|
| `#pragma cccc comptime`, `shared` | [Include blocks](macros-includes.md#include-blocks) |
| `#pragma cccc emit` | [Emit blocks](macros-emit.md#emit-blocks) |
| `#pragma cccc suite` | [testing-suites.md](testing-suites.md) |
| `#pragma cccc link("lib")` | Links a library, like `-l` ([security.md](security.md)) |
| `#pragma cccc diagnostic` | [warnings.md](warnings.md) |
| `#pragma cccc reader` | [Readers](macros-readers.md#pragma-forms) |
| `#pragma cccc end` | Closes a `comptime`, `suite` or `reader` block |
| `#pragma once`, `#pragma pack` | |
| `#pragma GCC visibility push(kind)` / `pop` | [Visibility regions](#visibility-regions) |

## Visibility regions

`#pragma GCC visibility push(default|hidden|internal|protected)` and `pop` set the visibility of the external declarations between them. The lowered C (`-m`, `-c=native`) carries it as an attribute on each declaration, so it holds wherever the serializer prints them:

```c
#pragma GCC visibility push(hidden)
int b;
void g(void);
#pragma GCC visibility pop
```

```c
__attribute__((visibility("hidden"))) int b;
__attribute__((visibility("hidden"))) void g(void);
```

| Case | Result |
|---|---|
| Declaration with its own `visibility` attribute | Keeps its own |
| `static` or block-scope declaration | Unaffected |
| `extern` declaration, never defined here | Hidden, as in gcc (clang leaves it default) |
| Redeclaration outside the region | Keeps the visibility of the first declaration |
| `pop` without `push`, or an unknown kind | Error |

Other pragmas cccc does not know are replayed at the top of the lowered output, so one that scopes a region (`push_options`/`pop_options`, `clang attribute push`) has no effect there.
