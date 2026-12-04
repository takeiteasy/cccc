# m1 step 8: pragma definitions

**Status: done.** Step 8 of [PLAN-m1.md](PLAN-m1.md#steps), issue [#30](https://github.com/takeiteasy/cccc/issues/30). Brings in sr.ht #1705 (pragma-block and whole-file readers).

Comptime functions handle pragmas; the [guide](macros-pragmas.md) has the rules.

## Definitions

| Definition | Handles |
|---|---|
| `pragma("ns", "name")` | `#pragma ns name` |
| `pragma("name")` | `#pragma cccc name` |

One parameter (`TokCursor *`) is a line pragma, two (`TokCursor *, Token *`) a `begin`/`end` block.

## Design

| Piece | Side |
|---|---|
| Built-in pragma table (`BUILTIN_PRAGMAS`), `pragma(...)` extraction, the `TK_PRAGMA` marker a use leaves, reader block and file tokens | core |
| Running handlers, `begin`/`end` pairing, rescanning (`syntax.c`, with the syntax macro machinery) | cccc |
| Emit event recording (`emit_events.c`), removing the preprocessor's call into `macros.c` | core |

The built-in `comptime`, `shared` and `emit` blocks steer preprocessing, so they are C handlers rather than comptime functions.

## Tests

`tests/suites/test_suite_pragmas.c`, `test_suite_reader_pragma.c`, `test_suite_include_one_line.c`; compile errors in `tests/macros/test_pragma_*.c` and `test_include_one_line_*.c`.
