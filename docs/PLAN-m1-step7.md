# m1 step 7: namespaced attribute definitions

**Status: done.** Step 7 of [PLAN-m1.md](PLAN-m1.md#steps), issue [#29](https://github.com/takeiteasy/cccc/issues/29).

Attribute handlers are keyed by namespace and name, so libraries cannot collide with each other or with built-ins. `@` is their [shorthand](PLAN-m1.md#-shorthand).

## Definitions

| Definition | Defines | Written |
|---|---|---|
| `attribute("name")` | `[[cccc::name]]` | `@name` |
| `attribute("ns", "name")` | `[[ns::name]]` | `@ns::name` |

## Rules

| Case | Result |
|---|---|
| `[[name]]`, `__attribute__((name))` | Built-ins only; never a handler |
| `[[ns::name]]` with a handler | The handler, even if the registry knows `name` in another namespace |
| Handler in `gnu`, `clang` or the empty namespace | Error |
| Handler for a built-in `cccc` name or a C23 standard name | Error |
| Second handler for a namespace and name | Error |

Member and parameter lookups (`MemberHasAttr`) name a `cccc` attribute `"name"` and others `"ns::name"`.

A function may register several, and asks which one reached it with `AttrTargetNamespace` and `AttrTargetAttribute`.

## Tests

`tests/suites/test_suite_attr_namespaces.c`; compile errors in `tests/macros/test_attr_handler_*.c` and `test_at_*.c`.
