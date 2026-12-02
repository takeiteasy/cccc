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
a [syntax macro](macros-syntax.md). Output, scope, rescanning and the `-E`,
`-m` and `--no-comptime` rules are those of syntax macros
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

## Reporting errors

`ReaderError(r, offset, message)` points at the line and column of byte
`offset` in the text, in whichever piece holds it.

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
