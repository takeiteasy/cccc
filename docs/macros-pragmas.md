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
from another handler's output. A block needs the directive form, the built-in
`#pragma cccc` `comptime`, `emit`, `shared` and `suite` blocks included.

## Order and scope

A handler applies from its definition onward, per input file, including through
headers. In a [REPL](repl.md#comptime-functions) session it applies to every
later line and `:load`-ed file, and a [`reload`](debugger-edit.md#comptime-code)
replaces the file's handlers with the ones its new text defines. Comptime function bodies ignore handled pragmas.

| Pragma with no handler at that point | Result |
|---|---|
| `#pragma cccc ...` | Error |
| Namespace that has a handler anywhere in the input | Error |
| Namespace that has a handler in another input only | Error: include the library |
| Any other namespace | `-Wcpp` warning, line ignored |

## Output modes

| Mode | Pragma uses |
|---|---|
| `--emit=preprocessed` | Printed as written |
| `--emit=expanded`, a native build | Replaced by the handler's output |
| `--emit=lowered` | Holds only generated definitions, not the output that replaces a use |
| `-fno-comptime` | Error |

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
| `#pragma GCC optimize`, `target`, `push_options`, `pop_options`, `reset_options` | [Option regions](#option-regions) |
| `#pragma clang attribute` | Error in a user file |
| `#pragma STDC FP_CONTRACT`, `FENV_ACCESS`, `CX_LIMITED_RANGE` | [Pragmas that keep their place](#pragmas-that-keep-their-place) |
| `#pragma GCC unroll`, `clang loop`, `unroll`, `nounroll` | [Pragmas that keep their place](#pragmas-that-keep-their-place) |
| `#pragma clang assume_nonnull begin` / `end` | Dropped |

## Visibility regions

`#pragma GCC visibility push(default|hidden|internal|protected)` and `pop` set the visibility of the external declarations between them. The lowered C (`--emit=expanded`, a native build) carries it as an attribute on each declaration, so it holds wherever the serializer prints them:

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

## Option regions

`#pragma GCC optimize("O2", ...)` and `target("avx2", ...)` add to the options in effect; `push_options` saves them, `pop_options` restores them and `reset_options` clears them. The lowered C carries the options as attributes on each function *defined* in the region, `static` ones included:

```c
#pragma GCC push_options
#pragma GCC optimize("O0")
int f(void) { return 1; }
#pragma GCC pop_options
```

```c
__CCCC_OPTIMIZE("O0") int f(void);
__CCCC_OPTIMIZE("O0") int f(void) { return 1; }
```

| Case | Result |
|---|---|
| Function with its own `optimize` or `target` attribute | Its own wins |
| Variables, types | Unaffected |
| VM | Ignored |
| `__CCCC_OPTIMIZE` on a host without the `optimize` attribute (clang) | Nothing, with no warning |
| `pop_options` without `push_options` | Error |

`target` does not change the feature macros the code after it is preprocessed with.

`#pragma clang attribute` is an error in a user file; write the attribute on each declaration.

## Pragmas that keep their place

`#pragma STDC FP_CONTRACT|FENV_ACCESS|CX_LIMITED_RANGE ON|OFF|DEFAULT` and the loop hints (`GCC unroll`, `clang loop`, `unroll`, `nounroll`) are printed in the lowered C where they apply, as `_Pragma`:

| Written | Lowered |
|---|---|
| `STDC` at file scope | Around each function defined under it: set before the function, `DEFAULT` after |
| `STDC` in a block | At the same place in the block |
| Loop hint before a loop | Right before the loop |

```c
int sum(int n) {
    int s = 0;
#pragma GCC unroll 4
    for (int i = 0; i < n; i++) s += i;
    return s;
}
```

```c
    _Pragma("GCC unroll 4")
    for (i = 0; i < n; i = i + 1)
        s = s + i;
```

| Case | Result |
|---|---|
| Loop hint at file scope | Error |
| Value other than `ON`, `OFF`, `DEFAULT` | Error |
| Hint before a statement that is not a block item (an unbraced `if` body) | Dropped |
| In a system header | Ignored |
| VM | Ignored |

`#pragma clang assume_nonnull begin` and `end` are dropped: the lowered C carries no nullability.

Other pragmas cccc does not know are replayed at the top of the lowered output, so one that scopes a region has no effect there.
