# Repetition in Syntax Macros

`$( ... )` in a [syntax macro](macros-syntax.md) pattern matches its contents
any number of times.

````c
// clang-format off
[[cccc::comptime(syntax("sum($( $x:expr ),*)"))]]
Token *sum(TokenSeq *x) {
    Token *out = `0`;
    for (int i = 0; i < TokSeqLen(x); i++)
        out = `${out} + (${TokSeqAt(x, i)})`;
    return `(${out})`;
}

sum(1, 2, a ? b : c); // -> (0 + (1) + (2) + (a ? b : c))
````

## Patterns

| Group | Matches its contents |
|---|---|
| `$( ... )*` | Any number of times |
| `$( ... )+` | At least once |
| `$( ... )?` | Once or not at all |
| `$( ... ),*`, `$( ... );+` | Repeated, with that token between rounds |

- The separator is one token, but no bracket, `*`, `+` or `?`.
- `$(` is written without a space. `$ (` matches a `$` and a bracket.
- Groups nest, and a group must hold something that is always there:
  `$( $( $x )? )*` is an error.

Common shapes:

| Pattern | Matches |
|---|---|
| `{ $( $v:ident ),* $(,)? }` | A list with an optional trailing comma |
| `{ $( $v:ident $( = $x:expr )? ),* }` | Entries with an optional part |
| `{ $( case $v:expr : $b:block )* }` | Rounds that open with a word |
| `{ $( $( $x:expr ),+ );* }` | A list of lists |

## What the handler gets

| `$x` is in | Parameter |
|---|---|
| no group, or only `?` groups | `Token *x`, `NULL` when absent |
| one `*` or `+` group | `TokenSeq *x`, one entry per round |
| two of them | `TokenSeq *x`, whose entries are `TokenSeq *` |

An entry is `NULL` when an inner `?` group was absent in that round, so all
captures of one group have lists of the same length:

````c
[[cccc::comptime(syntax("settings { $( $n:ident $( = $x:expr )? ; )* }"))]]
Token *settings(TokenSeq *n, TokenSeq *x) {
    Token *out = NULL;
    for (int i = 0; i < TokSeqLen(n); i++) {
        Token *value = TokSeqAt(x, i);
        if (!value)
            value = `-1`;
        out = `${out} int ${TokSeqAt(n, i)} = ${value};`;
    }
    return out;
}

settings { width = 80; height; } // -> int width = 80; int height = -1;
````

The functions on a `TokenSeq` are listed under
[token APIs](macros-api.md#token-lists).

## How rounds end

- A group takes as many rounds as match and never gives one back:
  `$( $x:ident )* $y:ident` never matches, because the group takes every name.
- A round that fails at its first token ends the group, and its separator stays
  for what follows. That is how `$(,)?` gets a trailing comma. A round that
  fails later fails the case.
- A round does not start at a literal that can follow the group, so
  `$( $x )* ;` ends at the `;`.
- `$x...` and `$x:expr` run up to any literal that can come next: the separator,
  the start of the next round, or what follows the group.

The error names everything that could have come at the furthest place:
`expected '=', ',' or '}'`.
