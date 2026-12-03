# m1 step 6: operator definitions

**Status: in progress.** Step 6 of [PLAN-m1.md](PLAN-m1.md#steps), issue [#28](https://github.com/takeiteasy/cccc/issues/28).

An **operator definition** binds a spelling, a fixity and a precedence to a **callee**. The parser rewrites each use into a call of that callee. `^^` and `<=>` are the first users.

```c
[[cccc::operator("<=>", infix, above("<"), none, __cccc_compare)]];
[[cccc::operator("^^", prefix, __cccc_reflect)]];
```

## Done when

- Infix, prefix and postfix operators work as described below, with suites and a guide.
- `^^name` and `a <=> b` need no include in runtime code.
- `test`, `test_macros` and `test_native_loose` pass; `CHANGELOG.md` has the entry. No new core-to-cccc edge.

## Definition

A file-scope attribute-declaration: `[[cccc::operator("sp", fixity, precedence, associativity, callee)]];`.

| Part | Values |
|---|---|
| Fixity | `infix`, `prefix`, `postfix` |
| Precedence | infix only: an integer, or `above("op")`, `below("op")`, `same("op")` naming a C operator |
| Associativity | infix only: `left` (default), `right`, `none` |
| Callee | an ordinary function, a comptime function, or `__cccc_reflect` / `__cccc_compare` |

An operator applies from its definition onward, in the file scope that defines it (per input file; `Quote()` templates see it too). Comptime bodies see only the definitions of the comptime program. Repeating an identical definition is allowed; a different one for the same spelling and fixity is an error.

## Precedence

| C operator | `*` `/` `%` | `+` `-` | `<<` `>>` | `<` | `==` | `&` | `^` | `\|` | `&&` | `\|\|` |
|---|---|---|---|---|---|---|---|---|---|---|
| Level | 130 | 120 | 110 | 90 | 80 | 70 | 60 | 50 | 40 | 30 |

- An integer equal to a C level joins it; any other integer from 10 to 140 is a new level.
- `above("<")` is halfway between `<` and the next tighter C level (100), so definitions naming the same neighbour share a level. `below` mirrors it; `same` joins the level.
- `<=>` is `above("<")`: looser than shift, tighter than relational.
- Joining a C level requires `left`. Operators sharing a new level share an associativity.
- Prefix and postfix operators bind like C's unary and postfix operators.

## Spellings

- One or more punctuator characters, written without spaces. No brackets, `,`, `;`, `#`, `@`, `$` or backtick, and no comment starts. A spelling is not both infix and postfix.
- A spelling that already parses as C in its position is an error: a built-in operator, infix `**` or `<-` (the rest can be a prefix operator), a prefix spelling made of prefix operators.
- Uses match adjacent punctuators, longest spelling first. The tokenizer is unchanged, so `-E` prints uses as written.

## Callees

| Callee | Use becomes | In comptime bodies |
|---|---|---|
| Function | a call, checked as one written out | yes, if the comptime program declares it |
| Comptime function | a comptime call with `Node *` operands | no (comptime-on-comptime is m2+) |
| `__cccc_reflect` | `__cccc_reflect(name)`; the operand is a name | yes |
| `__cccc_compare` | -1, 0 or 1 for arithmetic and pointer operands | yes |

`reflection.h` holds the `^^` and `<=>` definitions, and the same two are registered for runtime code. Struct operands of `<=>` are an error.

## Order of work

| # | Commit | Tests |
|---|---|---|
| 1 | This plan | `tools/doclinks.c` |
| 2 | `cccc::operator` attribute, table, spelling checks, precedence | loose `tests/macros/test_operator_*.c` errors |
| 3 | Infix parsing: C levels, new levels, associativity, function and comptime callees | `test_suite_operators.c` |
| 4 | Prefix and postfix | same suite |
| 5 | `__cccc_compare`, `^^` and `<=>` | same suite |
| 6 | Guide `macros-operators.md`, indexes, `CHANGELOG.md` | `tools/doclinks.c` |
