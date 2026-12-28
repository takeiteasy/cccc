# Attributes

GNU `__attribute__` and C23 `[[...]]`. The common diagnostic and layout attributes are implemented; a few more are parsed and ignored, and an unknown vendor attribute is an error.

Every attribute in the table also works as `@name` and `[[cccc::name]]`; the *Syntax* column lists its other spellings ([attributes-syntax.md](attributes-syntax.md)).

Status: **yes** has full semantics, **~** is parsed and mostly informational.

## Quick reference

| Attribute | Syntax | Status | Effect |
|---|---|---|---|
| `aligned(N)`, `packed` | GNU | yes | Layout ([attributes-layout.md](attributes-layout.md)) |
| `unused`, `maybe_unused` | GNU, C23 | yes | Suppress `-Wunused` |
| `deprecated`, `deprecated("msg")` | GNU, C23 | yes | `-Wdeprecated`, with the message |
| `comptime` | CCCC | yes | Compile-time execution ([attributes-cccc.md](attributes-cccc.md), [macros.md](macros.md)) |
| `format(printf\|scanf, ...)` | GNU | yes | Format-string checks ([attributes-format.md](attributes-format.md)) |
| `nodiscard`, `warn_unused_result` | C23, GNU | yes | `-Wnodiscard` (in `-Wall`) |
| `fallthrough` | C23 | yes | Suppresses `-Wfallthrough` (in `-Wextra`) |
| `noreturn` | C23, GNU | yes | `BTRAP` after calls; warns on returns |
| `error("msg")`, `warning("msg")` | GNU | yes | Compile-time error or warning when called, suppressed in statically dead code (dead `if`/`else` branches, `while(0)` bodies, short-circuit operands, ternary and elvis branches) |
| `nonnull`, `returns_nonnull` | GNU, C23 | yes | [attributes-nonnull.md](attributes-nonnull.md) |
| `unavailable` | GNU, `clang::` | yes | A call is an error ([attributes-gnu.md](attributes-gnu.md#unavailable)) |
| `cleanup(fn)`, `constructor`, `destructor` | GNU | yes | [attributes-cleanup.md](attributes-cleanup.md) |
| `sentinel`, `alloc_size`, `designated_init` | GNU | yes | [attributes-gnu.md](attributes-gnu.md) |
| `pure`, `const` | GNU | yes | An unused call is skipped; forwarded under a native build ([attributes-gnu.md](attributes-gnu.md#pure-and-const)) |
| `malloc` | GNU | ~ | No VM effect; forwarded under a native build ([attributes-gnu.md](attributes-gnu.md#malloc)) |
| `optimize(...)` | GNU, CCCC | ~ | Syntax-checked, then ignored in the VM with a warning; forwarded to gcc |
| `unsequenced`, `reproducible` | C23, `gnu::`, GNU | ~ | Placement-checked, no effect ([attributes-gnu.md](attributes-gnu.md#unsequenced-and-reproducible)) |
| `assume(e)` | GNU, `gnu::`, `clang::` | yes | Optimizer hint: `[[gnu::assume(n > 0)]];` type-checks `e` and does not evaluate it |
| any other `__attribute__`, `gnu::` or `clang::` name | GNU, clang | no | An error; `__has_attribute` is 0 |
| other recognized names | both | ~ | Parsed and ignored ([attributes-ignored.md](attributes-ignored.md)) |

## Pages

| Page | Covers |
|---|---|
| [attributes-feature-tests.md](attributes-feature-tests.md) | `__has_attribute`, `__has_feature` and the other `__has_*` operators |
| [attributes-layout.md](attributes-layout.md) | `aligned`, `packed`, `mode`, `vector_size`, `may_alias`, `transparent_union`, `unused`, `deprecated` |
| [attributes-format.md](attributes-format.md) | `format` |
| [attributes-cccc.md](attributes-cccc.md) | The CCCC-specific `comptime` attribute |
| [attributes-gnu.md](attributes-gnu.md) | `pure`, `const`, `unsequenced`, `reproducible`, `optimize`, `sentinel`, `alloc_size`, `malloc`, `designated_init`, `unavailable` |
| [attributes-cleanup.md](attributes-cleanup.md) | `cleanup`, `constructor`, `destructor` |
| [attributes-nonnull.md](attributes-nonnull.md) | `nonnull`, `returns_nonnull` |
| [attributes-syntax.md](attributes-syntax.md) | Spellings, the `@` shorthand, grammar position, `asm` labels |
| [attributes-ignored.md](attributes-ignored.md) | Parsed and ignored attributes |
