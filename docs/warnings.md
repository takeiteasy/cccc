# Warnings and Diagnostics

gcc/clang-style warning categories. Everything is off by default except `-Wdiv-by-zero`, `-Wattributes`, `-Wunknown-attributes`, `-Wdesignated-init`, `-Wtentative-definition-array`, the empty-declaration half of `-Wmissing-declarations`, `-Wdiscarded-qualifiers`, `-Wcompare-distinct-pointer-types`, and `-Wincompatible-pointer-types` and `-Wint-conversion`, which are errors (`-Wno-error=<name>` makes one a warning).

Warnings inside cccc's own headers, including `testing.h`, are not reported. Neither are `-Wpedantic` warnings for what their macros expand to in your code. Headers of your own warn as usual.

## Controls

| Flag | Effect |
|---|---|
| `-W<name>` | Enable one category |
| `-Wno-<name>` | Disable one category |
| `-Wall`, `-Wextra` | Enable the groups in [Names](#names) |
| `-Werror`, `--Werror` | Promote every enabled warning to an error |
| `-Werror=<name>` | Enable one category and make it an error |
| `-Wno-error=<name>` | Keep one category a warning, even after `-Werror` |
| `--list-warnings` | Print the accepted `<name>`s, one per line; a group name is followed by a tab and `group` |
| `--json` | One JSON object per diagnostic on stderr ([below](#machine-readable-output)) |

Options apply left to right. `-Werror=<name>` is sticky: a later `-Wno-error=<name>` has no effect, so use `-Wno-<name>` to remove the category and its promotion.

## Pragmas

```c
#pragma cccc diagnostic push                 // save the state
#pragma cccc diagnostic pop                  // restore it
#pragma cccc diagnostic ignored "-Wunused"   // suppress a category
#pragma cccc diagnostic warning "-Wunused"   // enable as a warning
#pragma cccc diagnostic error   "-Wunused"   // promote to an error
```

`push` and `pop` nest; an unmatched `pop` reports `-Wcpp`. `#pragma GCC diagnostic` and `#pragma clang diagnostic` act the same, so existing headers work unchanged, and unlike the `cccc` form they are passed through to `--emit=lowered` output. State is per token and takes effect at the pragma's position, including for the implicit-return warning at the end of a function.

## Per-test flags

`flags=` on a test applies warning options to that test only ([testing-flags.md](testing-flags.md)):

```c
[[cccc::test(return = 42, flags = "-Werror=conversion")]]
int test_no_conversion(void) { return 42; }
```

## Diagnostics inside macros

A diagnostic on a token from a macro body points at the invocation in your code, with a note
for each macro the token was expanded from, innermost first:

```
foo.c:12:     int b = BAD();
                      ^ error: undefined variable 'undeclared_b'
  note: expanded from macro 'BAD' at foo.c:3:15
```

| Token | Reported at |
|---|---|
| In a macro body | The outermost invocation, plus a note per macro |
| Written as a macro argument | Where you wrote it, no note |
| A macro invoked inside an argument | That invocation, plus a note for its macro |

Under `--json` the notes are the diagnostic's `"notes"` array. Comptime macros add their own
frames after these ([expansion backtrace](macros-debugging.md#expansion-backtrace)).

## Machine-readable output

`--json` replaces the human format; the `N warnings generated.` line is suppressed.

```json
{"severity":"warning","file":"foo.c","line":10,"column":5,"message":"unused variable 'x'","option":"-Wunused"}
{"severity":"error","file":"foo.c","line":20,"column":1,"message":"expected ';'","option":null}
```

| Field | Type | Meaning |
|---|---|---|
| `severity` | string | `"warning"` or `"error"` |
| `file` | string | Source path |
| `line`, `column` | number | 1-based |
| `message` | string | Diagnostic text |
| `option` | string or null | The `-W` name, or `null` for hard errors |

## Names

Group: **A** is in `-Wall`, **E** in `-Wextra`, **D** on by default, blank is standalone. `-Wconversion` also enables `sign-conversion` and `float-conversion`.

| Name | Group | Warns when |
|---|---|---|
| `unused` | A | Unused variables and similar |
| `implicit-function-declaration` | A | A call has no visible declaration[^implicit] |
| `implicit-int` | A | Implicit `int` |
| `return-type` | A | Missing or mismatched return, or a `noreturn` function that can return[^return] |
| `shadow` | A E | A declaration shadows another |
| `format` | A | Format string problems in `printf`/`scanf`-family calls ([attributes-format.md](attributes-format.md)) |
| `conversion` | A E | Narrowing integer conversion; umbrella for the next two |
| `sign-conversion`, `float-conversion` | | Implied by `conversion` |
| `sign-compare` | A E | Signed/unsigned comparison |
| `pointer-arith` | A E | Suspicious pointer arithmetic, and `sizeof`/`_Alignof` of a function |
| `pedantic` | A | Non-ISO constructs, including `T(args)` as a constructor call. Before C99, `//` comments warn once per file, not counting skipped `#if` blocks |
| `deprecated` | A | Use of a deprecated entity |
| `cpp` | A | `#warning`, unmatched diagnostic `pop`, unknown `__has_*` operator |
| `extra-tokens` | A | Extra tokens after a directive |
| `large-file-embed` | A | A large `#embed` |
| `cccc-macro` | A | CCCC comptime macro issues |
| `comptime-block-leak` | E | A `#pragma cccc comptime begin` block in an included header is left unclosed at EOF and auto-closed |
| `ignored-features` | A | A construct the VM does not honour: `_Atomic`, ignored attributes, file-scope `asm`, extended `asm` with outputs or `goto` labels, a function converted to `void *` and passed to a `-l` library function (not raised under a native build/`--emit=expanded`/`--emit=lowered`, where the asm runs) |
| `attributes` | A D | Unknown unscoped or foreign-namespace attribute names and ignored ones `__has_attribute` does not report ([attributes-ignored.md](attributes-ignored.md)), misuse such as `sentinel` on a non-variadic function, and the messages of `warning("msg")` |
| `user-defined-warnings` | A | Alias of `attributes`, Clang's name for user-defined warnings |
| `unknown-attributes` | D | A known attribute where it has no effect: in a namespace that lacks it (`[[cold]]`), or `@packed` with nothing to pack. An unknown `[[name]]` reports under `attributes`; an unknown `@name`, `[[cccc::name]]` or `__attribute__((name))` is an error. Silence with `-Wno-unknown-attributes` <!-- attr-ns: ok --> |
| `nodiscard` | A | Discarding a `nodiscard` result |
| `fallthrough` | E | Implicit switch fallthrough |
| `strict-prototypes` | E | A function declared without a prototype |
| `old-style-definition` | E | K&R function definition |
| `redundant-decls` | E | Same name declared twice with the same linkage in one scope |
| `static-array-size` | A | An array argument has fewer elements than the parameter's `static N` |
| `discarded-qualifiers` | A D | A pointer assignment drops a qualifier, including an array element's (`const int (*)[3]` to `int (*)[3]`) |
| `duplicated-branches` | | `then` and `else` are identical |
| `duplicated-cond` | | A condition repeats in an `if`/`else if` chain |
| `unused-value` | | A discarded expression has no side effects (`x + y;`) |
| `multichar` | A | `'ab'`-style constants[^multichar] |
| `main` | A | Suspicious `main()` signature |
| `switch-default` | A | `switch` has no `default:` |
| `switch-bool` | A | `switch` on a `bool` |
| `switch` | A | Enum `switch` missing an enumerator (unless `default:` exists) or with a `case` matching none |
| `switch-enum` | | Like `switch`, even when `default:` exists |
| `enum-compare` | A | Comparing values of different enum types |
| `float-equal` | A | `==` or `!=` on floating-point operands |
| `shift-negative-value` | A | Negative constant shift amount |
| `shift-overflow` | A | Shift amount at or past the promoted type's width |
| `div-by-zero` | A D | Integer `/` or `%` by a constant zero, where control can reach it[^div]. `division-by-zero`, Clang's name, is an alias |
| `logical-op` | A | A number other than 0 and 1 written as an operand of `&&` or `||` (`x && 4`). Macros, `sizeof` and enumerators are silent |
| `tautological-compare` | A | Self-comparison or an always-true/false unsigned range check (neither fires inside `#if`/`#elif`) |
| `sizeof-pointer-memaccess` | A | `sizeof(pointer)` as the size in `memset`/`memcpy`/`memmove`/`memcmp` |
| `incompatible-pointer-types` | A D | Implicit pointer conversion, or `?:` arms, between incompatible pointee types (not `void *`), including a nested qualifier (`char **` to `const char **`), a function pointer whose parameters differ in a qualifier, and `_Atomic T *` to `T *`; an error by default |
| `compare-distinct-pointer-types` | A D | `==`, `!=`, `<`, `<=`, `>`, `>=` between pointers to unrelated types (not `void *`) |
| `pointer-sign` | A | The same between integer types that differ only in signedness |
| `int-conversion` | A D | Integer to pointer or back without a cast, in assignment, initialization, `return` and prototyped arguments; a null pointer constant and a conversion to `bool` are exempt; an error by default |
| `cast-qual` | | A cast removes `const`, `volatile` or `restrict` |
| `cast-align` | | A cast raises the pointer target's alignment |
| `missing-prototypes` | | A non-static function is defined without a prior prototype |
| `missing-declarations` | | A non-static, non-inline function is defined without any prior declaration. On by default: a declaration that declares nothing (`int;`, `typedef int;`, `static struct S { ... };`), and a member declaration that adds no member ([types.md](types.md#unnamed-struct-members)) |
| `override-init` | A | An initializer replaces an earlier one: a repeated designator or index (`{[0]=1, [0]=2}`), an overlapping range, a positional value or whole list over a designated element, a different union member, or a member of a whole struct value (`{.p = sp, .p.x = 1}`). Warns once per override, so a range warns for each element it overrides. Also an assignment to a variable named like a member in place of a designator (`{.a = 1, b = 3}`); write `(b = 3)` to keep it |
| `excess-init` | A | A brace initializer has more elements than the target holds (array, struct, or an over-long string). Warns once per list. Flexible arrays and VLAs are never flagged |
| `auto-declarator` | A | `auto *p = &x;` or several `auto` declarators ([types.md](types.md#inferred-declarations)) |
| `unused-macros` | | A non-system `#define` is never expanded |
| `nonnull` | A | A null argument to a `nonnull` parameter, or null returned from `returns_nonnull` ([attributes-nonnull.md](attributes-nonnull.md)) |
| `maybe-nonnull` | | The same, but only on some paths or via a function that may return null; higher false-positive rate |
| `sentinel` | A | Missing or non-pointer-typed `NULL` sentinel ([attributes-gnu.md](attributes-gnu.md#sentinel)) |
| `tentative-definition-array` | D | A file-scope array is never given a size (`int a[];`), so it has one element |
| `designated-init` | D | Positional initializer for a `designated_init` struct ([attributes-gnu.md](attributes-gnu.md#designated_init)) |
| `native-name-collision` | A | `--emit=expanded`/a native build/`--emit=lowered`: a header-exposed enumerator collides with a file-scope identifier in a unit that does not include that header. Points at the declaration and the header, since the host compiler's own message names a deleted temp file |

Accepted, but nothing reports them: `null-dereference`, `restrict`, `array-bounds`, `stringop-overflow`, `stringop-truncation`.

[^return]: Control reaching the end counts, not the last statement: a function may end in a call to a `noreturn` function, an endless loop, a `switch` with a `default`, or a `goto`. Constant conditions such as `while (1)` are followed. A `switch` that names every enumerator needs no `default`. Where the end can be reached, the function returns 0, or a struct of zeros. A body holding comptime calls is checked once they are expanded.
[^div]: Silent in code a constant condition skips (`0 ? 1 / 0 : 2`, `if (0)`), after a `return`, and in `sizeof`. The program compiles, and the VM stops with an error if it runs the division. A local `int a[1 / 0];` has a run-time length. Where C requires a constant (`enum`, `case`, `_Static_assert`, a static initializer) the division is an error.
[^implicit]: A hard, unsuppressible error at `--std=c99` and later (and the `gnu` forms), as ISO C99 6.5.2.2p1 requires; `-Wno-implicit-function-declaration` only silences it at `--std=c89`/`gnu89`, where the call resolves as a variadic `int f(...)`. Under a native build it is always a hard error, because the guessed signature is never emitted into the generated C.

[^multichar]: A plain constant is read as bytes, first byte highest: `'ab'` is `0x6162`, and a UTF-8 `'é'` is two bytes, `0xc3a9`. Past four bytes the last four are kept and the constant also warns as too long. More than one character in a `u8`, `u`, `U` or `L` constant is an error.
