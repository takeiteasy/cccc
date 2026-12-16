# Readers

A reader is a comptime function that turns raw text into C. Write the call as
a name directly followed by backtick text, and the reader's tokens replace it.

````c
// clang-format off
[[cccc::comptime(reader("calc"))]]
Token *calc(const char *text, Reader *r) {
    if (!text[0])
        ReaderError(r, 0, "empty expression");
    Token *expr = Tokenize(text);
    return `(${expr})`;
}

int n = calc`6 * 7`;
````

Register with `[[cccc::comptime(reader("name"))]]` on a
`Token *f(const char *text, Reader *r)`. A name has one reader, and is not also
a [syntax macro](macros-syntax.md). Output, scope, rescanning and the `--emit=preprocessed`,
`--emit=expanded` and `--no-comptime` rules are those of syntax macros
([Trigger and scope](macros-syntax.md#trigger-and-scope),
[Output](macros-syntax.md#output)).

## Backtick text

| Form | Body |
|---|---|
| `` name`...` `` | One line |
| ```` name```...``` ```` | Several lines; single backticks need no escape, and a newline right after the opening fence is dropped |
| `` name`` `` | Empty |

The body is raw. It is not preprocessed or split into C tokens, so `'`, `"`,
`//` and a leading `#` are safe, and `\n` arrives as written.

| Rule | Detail |
|---|---|
| Backtick | `` \` `` is a literal backtick; a body cannot end in a single backslash |
| Line splices | A line ending in `\` joins the next, and `é` arrives as UTF-8 |
| Adjacent pieces | `` fmt`a` `b` `` is one call with the text `a`, newline, `b`; `` fmt`a` fmt`b` `` is two |
| Unclosed | An error, even in a skipped `#if` group |

A name with no registration before a backtick is an error. In comptime code a
bare `` `...` `` is a [token quote](macros-quoting.md#token-quotes), and
keywords never trigger (`` return`x` `` is `return` plus a quote).

## Pragma forms

For text too large or awkward for backticks, the same reader can take a block
or a whole file. Both work wherever a backtick call does.

````c
#pragma cccc reader sql
CREATE TABLE users (id INTEGER PRIMARY KEY, name TEXT);
#pragma cccc end

#pragma cccc reader sql "schema.sql"
````

| Form | The reader's text |
|---|---|
| `#pragma cccc reader name` ... `#pragma cccc end` | The lines between, each ending in a newline |
| `#pragma cccc reader name "path"` | The file's contents; the path resolves like a quoted `#include` |

Neither form processes backticks or escapes. A block body follows the line
splice rule above; a file arrives as it is, apart from line endings. A body line
reading `#pragma cccc end` closes the block. `_Pragma` cannot spell either form.
A block opens even in a skipped `#if` group, and takes every line up to its
`end`, directives included.

## Reporting errors

`ReaderError(r, offset, message)` points at the line and column of byte
`offset` in the text, in whichever piece or file holds it.

## Building declarations

A reader may return `NULL` and build functions and globals through the
[AST builders](macros-builders.md) instead. What it builds is declared before
the top-level declaration holding the call, after its `TokToplevel` tokens.

````c
[[cccc::comptime(reader("answer"))]]
Token *answer(const char *text, Reader *r) {
    Obj *fn = MakeFunction(text, GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
    }
    return NULL;
}

answer`the_answer`;
````

[`examples/ccccl`](../examples/ccccl/README.md) is a larger one: a Lisp whose
`define`s become C functions.
