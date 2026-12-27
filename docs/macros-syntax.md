# Syntax Macros

A syntax macro is a comptime function that rewrites the tokens after a
keyword-like name, before the program is parsed. It returns a `Token *`,
usually written as a [token quote](macros-quoting.md#token-quotes).

````c
// clang-format off
[[cccc::comptime(syntax("unless ($cond:expr) $body:block"))]]
Token *unless(Token *cond, Token *body) {
    return `if (!(${cond})) ${body}`;
}

unless (n > 0) { puts("empty"); }   // -> if (!(n > 0)) { puts("empty"); }
````

For text that is not C, use a [reader](macros-readers.md).

## Registering

| Form | Registration | Signature |
|---|---|---|
| Pattern | `[[cccc::comptime(syntax("name pattern..."))]]` | One `Token *` per capture, matched by name |
| Cursor | `[[cccc::comptime(syntax("name"))]]` | `Token *f(TokCursor *c)` |

Several functions may register one name. Each is a case, tried in declaration
order, and the first match wins. Pattern and cursor cases mix. All cases of a
name come from one file.

````c
[[cccc::comptime(syntax("check ($cond:expr);"))]]
Token *check_plain(Token *cond) {
    return `if (!(${cond})) abort();`;
}

[[cccc::comptime(syntax("check ($cond:expr, $msg:string);"))]]
Token *check_msg(Token *cond, Token *msg) {
    return `if (!(${cond})) { puts(${msg}); abort(); }`;
}
````

## Patterns

The first word is the name. Other tokens match exactly, and captures take token
trees: one token, or a balanced `(...)`, `[...]` or `{...}` group. Nothing is
parsed.

| Capture | Matches |
|---|---|
| `$x` | One token tree |
| `$x:ident`, `:int`, `:float`, `:string`, `:const` | One token of that kind (`:const` is any literal) |
| `$x:list`, `:array`, `:block` | A `(...)`, `[...]` or `{...}` group, brackets included |
| `$x...` | Any tokens up to the next pattern literal at bracket depth 0 |
| `$x:expr` | An expression-shaped run up to the next pattern literal |
| `$( ... )*`, `+` or `?` | A [repeated or optional group](macros-syntax-repeat.md) |

- `:kind` and `...` touch the name. A literal `:` after a capture takes a space
  (`$x : y`).
- `$x...` and `$x:expr` take at least one token and need a literal after them.
- `:expr` checks shape only: a `,` or `;` at depth 0 does not match, and a `?`
  pairs with its `:`. Write a comma expression in parentheses. `1 +` matches and
  fails later, in the expanded code.

## Cursor form

A name-only registration gets a cursor over the tokens after the name and
consumes what it needs. The returned tokens replace the name and everything
consumed.

````c
[[cccc::comptime(syntax("swap"))]]
Token *swap(TokCursor *c) {
    Token *a = TokExpectIdent(c);
    TokExpectPunct(c, ",");
    Token *b = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    Token *t = Tokenize(Gensym("t"));
    return `{ typeof(${a}) ${t} = ${a}; ${a} = ${b}; ${b} = ${t}; }`;
}

swap x, y;
````

The cursor functions are listed under [token APIs](macros-api.md#token-apis).
`TokExpectPunct` takes a bracket alone: an opening one moves into its group, a
closing one moves out.

## Trigger and scope

- From its first registration on, including in an included header, the name acts
  as a keyword in runtime code. Every use expands, so `int unless = 3;` is an
  error. Earlier uses are ordinary identifiers.
- A use tries only the cases registered before it.
- A registration applies in its file and in files that include it, never in
  another command-line input. In a [REPL](repl.md#comptime-functions) session
  it applies to every later line and `:load`-ed file.
- A [`reload`](debugger-edit.md#comptime-code) replaces the file's
  registrations with the ones its new text makes.
- Comptime function bodies do not expand syntax macros.
- Comptime code calls a runtime function whose body uses a syntax macro once
  that body is expanded; a call before then is an error.[^lookup]

## Output

| Topic | Rule |
|---|---|
| Rescanning | The output is expanded again, so a use at its end may read the source that follows. The limit is 128 levels |
| `NULL` | No tokens |
| Macros | Output and template text are expanded with the macros defined at the end of the use's file |
| Directives | Output cannot contain them |
| Hygiene | `Gensym(prefix)` gives a fresh name |
| File scope | `TokToplevel(t)` emits `t` before the declaration that holds the use, such as a helper function |
| Declarations | The [AST builders](macros-builders.md) work; what they build is declared before the declaration holding the use |

Syntax macros see no types, because they run before the parse. For typed
behaviour, expand to a call of an ordinary comptime function:

````c
[[cccc::comptime(syntax("foreach ($x:ident in $coll:expr) $body:block"))]]
Token *foreach(Token *x, Token *coll, Token *body) {
    return `__foreach(${x}, ${coll}, ${body});`;
}
````

## Errors

- When no case matches, the error is that of the case that got furthest, with a
  note per case. A failed case's `TokToplevel` tokens are dropped.
- An error in expanded code points at the use, with a note naming the macro and
  its definition.
- `TokError(c, msg)` is fatal; a failed `TokExpect*` only rejects the case.
- A use under `-fno-comptime` is an error.

To see the expansion, use `--emit=expanded`; `--emit=lowered` holds only generated
definitions. `--emit=preprocessed` prints uses as written.

[^lookup]: A declaration that uses a syntax macro is visible only to uses after
    it; other declarations are visible from anywhere in the file. A call to a
    function whose body is not yet expanded stops with `'f' is called before
    its body is expanded`, such as one from the macro that body uses; a build
    that never makes the call is unaffected.
