# m1 step 9: attribute pass-through

**Status: done.** Unknown pragmas moved to [#88](https://github.com/takeiteasy/cccc/issues/88). Step 9 of [PLAN-m1.md](PLAN-m1.md#steps), issue [#31](https://github.com/takeiteasy/cccc/issues/31).

## Behaviour

| Item | VM | Lowered C |
|---|---|---|
| `visibility`, `section`, `target`, `always_inline`, `noinline`, `flatten`, `cold`, `hot`, `used`, `__declspec` | Ignored | Printed on the declaration |
| `weak` | Strong beats weak; undefined is null | Survivor printed, with `weak` |
| `alias` | Uses bound to the target | Same; the alias is not emitted |
| `mode` | Type replaced | Prints as the replaced type |
| `may_alias` | Ignored | Printed on the typedef or struct |
| `transparent_union` | Arguments converted to the union | Printed on the union |
| `asm` label on a variable | Ignored | Printed |

Unknown `[[ns::name]]` and unscoped attributes warn and are dropped. Symbol attributes on a typedef, struct, member or pointer warn and are dropped; `__declspec` after `struct` or `union` is printed.

## glibc

Headers compiled one at a time with `-I /usr/include -D_GNU_SOURCE`:

| Target | Compile | Failing |
|---|---|---|
| arm64, glibc 2.39 | 220 of 221 | `<regexp.h>`, by its own `#error` |
| x86_64 | 112 of 113 top-level headers | `<regexp.h>`, by its own `#error`; `<link.h>` compiles with the layout-only [`vector_size`](attributes-layout.md#vector_sizen) and `<tgmath.h>` is cccc's own copy |

## Not done

Unknown pragmas are still moved to the top of lowered output with the other directives. The serializer does not keep declarations in source order, so a pragma has no fixed place to print; `#pragma GCC visibility` is the exception, carried on each declaration ([macros-pragmas.md](macros-pragmas.md#visibility-regions)).

## Tests

`tests/suites/test_suite_attr_mode.c`, `test_suite_transparent_union.c`; loose `tests/test_weak_*.c`, `test_alias_*.c`, `test_attr_mode_*.c`, `test_attr_opaque_*.c`.
