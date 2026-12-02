# m1 step 5: syntax macros and readers

**Status: done.** Step 5 of [PLAN-m1.md](PLAN-m1.md#steps), issue [#27](https://github.com/takeiteasy/cccc/issues/27). Brings in sr.ht #1701 (pattern macros), #1702 (readers) and #1703 (cursor form) from trunk's backlog.

A **syntax macro** is a comptime function that rewrites the tokens after a keyword-like name, before the main parse. A **reader** is a comptime function that turns raw text, written `` name`...` ``, into tokens. Both return `Token *`. A bare `` `...` `` is a **token quote**, the `Token *` template they build output with.

```c
[[cccc::comptime(syntax("unless ($cond:expr) $body:block"))]]
Token *unless(Token *cond, Token *body) {
    return `if (!(${cond})) ${body}`;
}

unless (n > 0) { puts("empty"); }   // -> if (!(n > 0)) { puts("empty"); }
```

## Done when

- Pattern macros, cursor macros and readers work as described below, with suites and guides.
- `` `...` `` is a token quote (a `Token *`); `Node *` templates stay with `Quote()`.
- Single-line, triple-backtick and adjacent pieces work as in [Backtick text](#backtick-text).
- `examples/ccccl/` is back as a `lisp` reader, run inline by a suite.
- `test`, `test_macros` and `test_smoke` pass; `CHANGELOG.md` has the entry. No new core-to-cccc edge (see [Seams](#seams)).

## Scope

| In | Out |
|---|---|
| #1701 pattern macros | `@name` attribute shorthand: [step 7](PLAN-m1.md#-shorthand) |
| #1702 readers | #1704 repetition groups (`$( ... ),*`): m2+ |
| #1703 cursor form (the pattern matcher is built on it) | #1705 pragma-block and whole-file readers: step 8, with pragma definitions |
| Token quotes | Syntax macros and readers inside comptime function bodies (see [Rules](#rules)) |
| | Backtick `Node *` templates |

## Registration

Both forms are comptime functions, registered with an option on `[[cccc::comptime]]`, the same shape as `comptime(attribute(...))` and steps 7/8's `attribute("ns", "name")`/`pragma("ns", "name")`.

| Form | Registration | Signature |
|---|---|---|
| Pattern macro | `[[cccc::comptime(syntax("name pattern..."))]]` | one `Token *` parameter per capture, matched by name |
| Cursor macro | `[[cccc::comptime(syntax("name"))]]` | `Token *f(TokCursor *c)` |
| Reader | `[[cccc::comptime(reader("name"))]]` | `Token *f(const char *text, Reader *r)` |

Names are bare (no namespace): the trigger is a plain identifier. Several functions may register one syntax macro name; each is a case, tried in declaration order, first match wins. All cases of a name come from one file: a case in a second file is an error naming both. A reader name has one function, and a name is not both a syntax macro and a reader.

## Syntax macros

**Trigger.** From its first registration onward, including from an included header, the name is keyword-like in runtime code. Every later use expands; a use no case matches is an error (`int unless = 3;` is an error). Uses before the registration are ordinary identifiers. A use tries the cases registered before it.

**Patterns.** The first word is the name. Literal tokens must match exactly; captures are token trees, nothing is parsed:

| Capture | Matches |
|---|---|
| `$x` | one token, or one balanced `(...)`, `[...]` or `{...}` group |
| `$x:ident`, `:int`, `:float`, `:string`, `:const` | one token of that kind (`:const` is any literal) |
| `$x:list`, `:array`, `:block` | a `(...)`, `[...]` or `{...}` group, brackets included |
| `$x...` | any tokens up to the next pattern literal at bracket depth 0 |
| `$x:expr` | an expression-shaped run up to the next pattern literal |

The `:` of a capture kind and `...` touch the name; a literal `:` after a capture takes a space (`$x : y`).

`$x...` and `$x:expr` take at least one token, and need a pattern literal after them: a registration where one ends the pattern or is followed by a capture is an error. The literal ends the run even inside an expression, except as below.

`:expr` checks shape, not validity:

- A `,` or `;` at depth 0 is a non-match; a comma expression needs parentheses.
- `?` and `:` pair up, so a `:` literal does not stop at the `:` of a conditional.
- `1 +` matches, and fails in the expanded output.

When `$x` is followed by the wrong token, the no-match error says that `$x` is one token or group and names `$x:expr` and `$x...`.

**Cursor form.** A name-only registration gets a cursor over the tokens after the name and consumes what it needs; the expansion replaces the name plus everything consumed.

```c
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
```

| Function | Does |
|---|---|
| `TokPeek(c)`, `TokNext(c)` | look at / take one token tree |
| `TokExpectIdent(c)`, `TokExpectPunct(c, "p")` | take one, error if it is not that |
| `TokExpectList(c)`, `TokExpectBlock(c)`, `TokExpectArray(c)` | take a `(...)`, `{...}` or `[...]` group |
| `TokRest(c)` | take the rest of the enclosing group |
| `TokUntil(c, "p")` | take the tokens before `p`, as `$x...` does |
| `TokExpectExpr(c, "p")` | take the expression before `p`, as `$x:expr` does |
| `TokError(c, msg)` | error at the cursor position, always fatal |
| `TokOpen(t)`, `TokAtEnd(c)` | start a cursor on a token list / nothing is left |
| `TokText(t)`, `TokKind(t)`, `TokIs(t, "x")` | spelling, class and spelling test of a list's first token |

`TokExpectPunct` takes a bracket alone: an opening one moves into the group, which ends at the matching bracket, and a closing one moves out. Trees taken from a cursor are copies.

The pattern matcher is a cursor client: each capture kind is one `TokExpect*` call. A failed `TokExpect*` in a syntax macro is a non-match: the next case runs with a fresh cursor. When no case matches, the error is the failure of the case that got furthest, at its token, with a note per case. Cursor and pattern cases mix freely. A failed case's `TokToplevel` tokens are dropped; its other side effects stay.

**Output.** The returned tokens replace the use and are rescanned for further syntax macros and readers, as C rescans a macro: a use at the end of the output may read the source that follows. Rescanning stops at a depth of 128 with an error listing the chain. NULL means no tokens. Output is macro-expanded (see [Rules](#rules)) and cannot contain directives. `TokToplevel(t)` emits tokens at file scope (a hoisted helper); `Gensym(prefix)` gives fresh names for hygiene.

Macros see no types: they run before the parse. Expanding to a call of an ordinary comptime function gives typed behaviour:

```c
[[cccc::comptime(syntax("foreach ($x:ident in $coll:expr) $body:block"))]]
Token *foreach(Token *x, Token *coll, Token *body) {
    return `__foreach(${x}, ${coll}, ${body});`;
}
```

## Readers

```c
[[cccc::comptime(reader("fmt"))]]
Token *fmt(const char *text, Reader *r) {
    // build C source from text, return Tokenize(src)
}

fmt`Hello {name}, you are {age} years old\n`;
```

- An identifier directly followed by a backtick or fence (no whitespace) is a reader call.
- Keywords never trigger: in comptime code `` return`x` `` is `return` plus a token quote.
- An unregistered name before a backtick is an error. The scope rule is the syntax macro rule.
- `ReaderError(r, offset, msg)` reports at the file:line:col of a byte offset into the text, in whichever piece holds it.
- A reader or syntax macro may build declarations through the AST builders (`MakeFunction`, `FnSetBody`, ...), as a pre-parse file-scope call does. A reader that only builds returns NULL. What is built is declared before the top-level declaration holding the use, after its `TokToplevel` tokens.
- A failed `TokExpect*` in a reader is an error.

## Backtick text

Token quotes and reader calls share one lexical form.

| Form | Body |
|---|---|
| `` `...` `` | one line; a newline before the closing backtick is an error |
| ```` ```...``` ```` | may span lines; single backticks need no escape; a newline right after the opening fence is dropped |
| `` `` `` | empty |

The body is raw: not preprocessed, and no escapes are processed, so `\n` reaches the output as written. `` \` `` is a literal backtick. Backslashes pair up as in a C string, so `` `a\\` `` closes and holds `a\\`; a body cannot end in a single backslash. There is no dedent and no language tag. A reader body is not split into C tokens, so `'`, `"`, `//` and a `#` at the start of a line are safe.

The file-wide passes before tokenizing apply inside a body too: a line ending in `\` joins the next one, and `\u00e9` arrives as UTF-8.

An unclosed backtick is an error even in a skipped `#if` group, and `#x` on a backtick argument is an error.

**Adjacent pieces** merge after preprocessing, and never fuse into one token:

| Written | Result |
|---|---|
| `` `return` `x;` `` | one token quote: `return x ;` |
| `` fmt`a` `b` `` | one `fmt` call with the text `a`, newline, `b` |
| `` fmt`a` fmt`b` `` | two calls |

Only the first piece carries a reader name. A `${...}` splice cannot span pieces.

## Token quotes

A bare `` `...` `` is a `Token *` template, built in, so it works in any comptime function without ordering concerns. It is valid only inside a comptime function; elsewhere it is an error (reader calls stay valid in runtime code).

```c
[[cccc::comptime(syntax("check ($cond:expr);"))]]
Token *check(Token *cond) {
    return ```
        if (!(${cond}))
            abort();
    ```;
}
```

- `${expr}` splices a `Token *`; `expr` is ordinary C, macro-expanded with the file's macros (not a `#define` inside the same comptime function). It may contain a token quote.
- A splice inserts the tokens as they are, with no added parentheses: write `(${x}) * 2`, as in a `#define`.
- `${` inside a string, character literal, comment or backtick text in the template is text.
- `Node *` templates use `Quote("$1 + 1", x)`. Only a `Token *`, a `void *` or a null constant converts to `Token *` in comptime code, and `Token *` to `Node *` is an error that names `Quote()`. Checking the other reflection types is [#49](https://github.com/takeiteasy/cccc/issues/49).
- `CurrentToken`, `TokenFromNode`, `SyntheticToken` and `AttrTargetToken` return one-token lists.

## Rules

| Topic | Rule |
|---|---|
| When | Bodies are captured by the tokenizer; expansion runs in cccc's pre-parse pass, after preprocessing and comptime extraction, in source order |
| Comptime bodies | Syntax macros and readers expand in runtime code only. In a comptime function body a trigger name is an ordinary identifier. Comptime-on-comptime is m2+ |
| Comptime lookups | A runtime declaration that names a trigger is not visible to comptime code; a function whose body does is visible by its signature only ([#52](https://github.com/takeiteasy/cccc/issues/52)) |
| Visibility | Per input file, like a C macro: a registration applies in its own file and in files that include it, never in another command-line input |
| Output macros | Expansion output and template text are macro-expanded with the macros defined at the end of the use's input file, so `NULL` and a header's macros work. An `#undef` after the use hides the macro from it |
| Diagnostics | An error in expanded output points at the trigger, with a note naming the macro and its definition |
| `-E` | Prints uses as written; each backtick piece is re-emitted verbatim in its own delimiters |
| `-m`, `-c=generated` | Show the expanded C |
| `--no-comptime` | A syntax macro or reader use is an error |

## ccccl

Trunk's `examples/ccccl/` (a small Lisp lowered to C at comptime) returns as a `lisp` reader. Its lowering already builds functions through `MakeFunction`/`FnSetBody`/`Quote` from a pre-parse file-scope call, so the reader keeps that code and returns NULL. Port edits: `@comptime` to `[[cccc::comptime]]`, `@shared` to `#pragma cccc shared` blocks, step 4's renamed accessors, and `ccccl_compile` reading the reader's text instead of `CCCCL_LISP_PATH`.

The suite `#include`s the comptime sources and `runtime/ccccl_rt.c` (`-I` paths on its `// CCCC_FLAGS:` line) and ports trunk's `append` example:

```c
lisp```
     (define (append x y)
       (cond ((eq x nil) y)
             (t (cons (car x) (append (cdr x) y)))))
     (define (letters) (quote (e f g)))```

// main: append(append((A B), (C D)), letters()) prints (A B C D E F G), as append_main.c
```

Each `lisp` call is its own namespace. The file input, the `fs` capability it needed, its `build.c` and program mode (executable top-level forms) are dropped; reading `.lisp` files returns with #1705's whole-file form in step 8.

## Seams

| Piece | Side |
|---|---|
| Raw-body token kind in the tokenizer, piece merging, `-E` re-emission, the parser's error for an unexpanded use | core |
| `syntax(...)`/`reader(...)` options in comptime extraction (`read_macro_attr_options`) | core, where extraction already lives; moves with it in step 16 |
| Registry, matcher, cursor, expansion pass (`src/cccc/syntax.c`), token quote lowering in comptime compilation | cccc |
| Output macro expansion | a core preprocessor entry point called from cccc |

The expansion pass runs at the start of `cc_execute_inline_macros`, so core gains no call into cccc.

## Order of work

A leftover backtick token is a fatal error before parsing, so `expect_compile_error` suite cases cannot catch it: its negative tests are loose `EXPECT_COMPILE_ERROR` files.

| # | Commit | Tests |
|---|---|---|
| 1 | **Done.** Tokenizer: single-line and fenced pieces as one raw token; preprocessor passes them through and merges adjacent ones; `-E` re-emits them; parser error on a leftover | loose `-E` and compile-error tests |
| 2 | **Done.** `Token *` comptime API: `Tokenize` and the cursor functions (`src/cccc/syntax.c`) | `test_suite_token_api.c`, loose `tests/macros/test_tok_*.c` errors |
| 3 | **Done.** Token quotes in comptime function bodies; `macros-quoting.md` documents them. `tools/doclinks.c` matches fence lengths, so guides can show fenced pieces | token quote suite |
| 4 | **Done.** Registration and the pre-parse expansion pass: cursor macros, trigger, scope, one-file rule, rescanning, output macro expansion, `TokToplevel`, non-match on a failed `TokExpect*`, diagnostics | `test_suite_syntax_macros.c` |
| 5 | **Done.** Pattern macros on the cursor, with `TokUntil` and `TokExpectExpr` | same suite |
| 6 | **Done.** User readers, `ReaderError`; declarations built through the AST builders by a reader or syntax macro | `test_suite_readers.c` |
| 7 | **Done.** ccccl as a `lisp` reader | `test_suite_reader_lisp.c` |
| 8 | **Done.** Guides (`macros-syntax.md`, `macros-readers.md`), `docs/README.md`, `CHANGELOG.md`, this plan marked done | `tools/doclinks.c` |
