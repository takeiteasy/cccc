# Repeating Tokens

`$( ... )` repeats: in a [syntax macro](macros-syntax.md) pattern it matches its
contents any number of times, and in a
[token quote](macros-quoting.md#token-quotes) it writes them once per entry.

````c
// clang-format off
#define STR(x) #x

[[cccc::comptime(syntax("enum_str $name:ident { $( $v:ident $( = $x:expr )? ),* }"))]]
Token *enum_str(Token *name, TokenSeq *v, TokenSeq *x) {
    return ```
        enum ${name} { $( ${v} $( = ${x} )? ),* };
        const char *name_of(enum ${name} e) {
            switch (e) {
                $( case ${v}: return STR(${v}); )*
            }
            return "?";
        }
    ```;
}

enum_str Color { RED, GREEN = 5, BLUE }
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

## In token quotes

| Group | Writes its contents |
|---|---|
| `$( ... )*`, `$( ... ),*` | Once per entry, with the separator in between |
| `$( ... )+`, `$( ... );+` | The same, and an empty list is an error |
| `$( ... )?` | Once, unless a `${...}` in it is empty |

- A `TokenSeq *` in a group gives its next entry each round. A `Token *` is
  written again each time.
- A list steps in the outermost group around it. A list of lists takes one group
  for each level: `$( { $( ${x} ),* } ),*`.
- Lists in one group must have the same length, and a repeated group needs at
  least one.
- `$(` in a string, character literal or comment is text.

A `${...}` is evaluated once, before the group repeats. To write something
computed from each entry, build a second list:

````c
[[cccc::comptime(syntax("doubled($( $x:int ),*)"))]]
Token *doubled(TokenSeq *x) {
    TokenSeq *twice = TokSeqNew();
    for (int i = 0; i < TokSeqLen(x); i++)
        TokSeqAdd(twice, `(${TokSeqAt(x, i)} * 2)`);
    return `{ $( ${twice} ),* }`;
}

int a[] = doubled(1, 2, 3); // -> { (1 * 2), (2 * 2), (3 * 2) }
````

A group is also faster than growing a list with `` out = `${out} ...` ``, which
copies `out` every round.

## How rounds end in a pattern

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
